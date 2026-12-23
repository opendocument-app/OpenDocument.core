cmake_minimum_required(VERSION 3.20)

# Avoid warning about DOWNLOAD_EXTRACT_TIMESTAMP in CMake 3.24:
if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.24.0")
    cmake_policy(SET CMP0135 NEW)
endif ()

project(odr LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_SHARED_LIBS "Build using shared libraries" ON)
option(ODR_TEST "enable tests" OFF)
option(ODR_TEST_FETCH_DATA "Fetch the test data pinned in test/data.cmake" OFF)
option(ODR_CLI "enable command line interface" ON)
option(ODR_WITH_HTTP_SERVER "Build the HTTP server (requires cpp-httplib)" ON)
option(ODR_CLANG_TIDY "Run clang-tidy static analysis" OFF)
option(ODR_PYTHON "Build Python bindings" OFF)
option(ODR_JNI "Build JNI bindings" OFF)
option(ODR_APPLE "Build Objective-C bindings as a framework" OFF)
option(ODR_WASM "Build WebAssembly bindings" OFF)
# Without it, configuring downloads the one `frontend/cmake/esbuild.cmake` pins.
set(ODR_ESBUILD "$ENV{ODR_ESBUILD}" CACHE FILEPATH
        "The esbuild that bundles the scripts and stylesheets of the pages")
set(ODR_FRONTEND_MINIFY_DEFAULT ON)
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(ODR_FRONTEND_MINIFY_DEFAULT OFF)
endif ()
option(ODR_FRONTEND_MINIFY "Minify the scripts and stylesheets of the pages" ${ODR_FRONTEND_MINIFY_DEFAULT})
# The environment names it too, so a build that goes through conan, a wheel or
# a script gets it without a flag of its own.
set(ODR_PAGE_MODULE "$ENV{ODR_PAGE_MODULE}" CACHE FILEPATH
        "The odr-page.js an editable page computes formulas and takes others' edits with")
set(ODR_FORMULA_MODULE "$ENV{ODR_FORMULA_MODULE}" CACHE FILEPATH
        "Deprecated, ODR_PAGE_MODULE")
if (NOT ODR_FORMULA_MODULE STREQUAL "")
    message(DEPRECATION "ODR_FORMULA_MODULE is ODR_PAGE_MODULE now")
    if (ODR_PAGE_MODULE STREQUAL "")
        set(ODR_PAGE_MODULE "${ODR_FORMULA_MODULE}")
    endif ()
endif ()

if (ODR_CLANG_TIDY)
    find_program(CLANG_TIDY_COMMAND NAMES clang-tidy)
    if (NOT CLANG_TIDY_COMMAND)
        message(FATAL_ERROR "ODR_CLANG_TIDY is ON but clang-tidy was not found")
    endif ()
    configure_file(.clang-tidy "${CMAKE_CURRENT_BINARY_DIR}/.clang-tidy" COPYONLY)
    set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_COMMAND}")
    if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.25")
        # Retain the configured compiler's standard-library include paths.
        set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
        list(APPEND CMAKE_CXX_CLANG_TIDY -p "${CMAKE_BINARY_DIR}")
    endif ()
endif ()

include(GNUInstallDirs)

# TODO defining global compiler flags seems to be bad practice with conan
# TODO consider using conan profiles
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR
        CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # using clang or gcc

    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")
    # libstdc++ 15 puts `#pragma GCC unroll 4` on the loop of std::find_if,
    # which clang cannot honour for every iterator.
    if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-pass-failed")
    endif ()
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0 -g")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3")
    # debugging
    #set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -D_GLIBCXX_DEBUG")
    # benchmarking
    #set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -fno-omit-frame-pointer")
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    # using Visual Studio C++

    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /EHsc")
endif ()

# No fused multiply-add: it rounds once where x86-64 rounds twice, so arm64
# would write other numbers.
if (NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif ()

# MSVC reads sources in the system codepage by default; force UTF-8 so non-ASCII
# literals (e.g. the PDFDocEncoding table) compile (C2015) and encode correctly.
# GCC/Clang already default to UTF-8.
add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

find_package(pugixml REQUIRED)
# A compact `xml_node_struct` is 12 bytes rather than 64, and the engines keep
# the dom resident as their backing store. The define is ABI affecting and a
# mismatch is silent, so it rides on the imported target and is paired with
# `header_only` in conanfile.py. See AGENTS.md.
set_property(TARGET pugixml::pugixml APPEND PROPERTY
        INTERFACE_COMPILE_DEFINITIONS PUGIXML_COMPACT)
find_package(md4c REQUIRED)
find_package(miniz REQUIRED)
find_package(botan REQUIRED)
find_package(fmt REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(OpenJPEG REQUIRED)
find_package(JPEG REQUIRED)
find_package(utf8cpp REQUIRED)
find_package(LibArchive REQUIRED)

set(PRE_CONFIGURE_FILE "src/odr/internal/git_info.cpp.in")
set(POST_CONFIGURE_FILE "${CMAKE_CURRENT_BINARY_DIR}/src/odr/internal/git_info.cpp")
# An explicitly injected `GIT_HEAD_SHA1` wins over the working tree, which is
# what lets a release identify itself by its tag. Without that, the Apple
# release would be circular: `Package.swift` must carry the checksum of an
# artifact built from the commit that contains `Package.swift`, and baking the
# working-tree sha into the binary makes the checksum change every time the
# checksum is written. Identifying by tag breaks the loop, and is the more
# useful answer for a released artifact anyway.
if (EXISTS "${PROJECT_SOURCE_DIR}/.git" AND NOT DEFINED GIT_HEAD_SHA1)
    set(ODR_GIT_WATCHED TRUE)
    include("cmake/git_watcher.cmake")
else ()
    set(ODR_GIT_WATCHED FALSE)
    if (NOT DEFINED GIT_HEAD_SHA1)
        set(GIT_HEAD_SHA1 "unknown")
    endif ()
    if (NOT DEFINED GIT_IS_DIRTY)
        set(GIT_IS_DIRTY "false")
    endif ()
    configure_file("${PRE_CONFIGURE_FILE}" "${POST_CONFIGURE_FILE}" @ONLY)
endif ()

# The renderer's own stylesheets and scripts, embedded into the library so that
# nothing has to be shipped beside it. esbuild bundles and minifies them.
set(ODR_FRONTEND_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/frontend")
include("frontend/cmake/esbuild.cmake")
include("frontend/cmake/bundles.cmake")
# Generated rather than installed: it is an implementation detail of one source
# file, and a consumer of the installed headers must not see it.
set(ODR_FRONTEND_ASSETS_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/odr/internal/html/frontend_assets.hpp")
set(ODR_FRONTEND_BUNDLE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/frontend")
odr_find_esbuild(ODR_ESBUILD_PROGRAM "${ODR_ESBUILD}" "${ODR_FRONTEND_BUNDLE_DIRECTORY}")

set(ODR_FRONTEND_BUNDLE_PATHS "")
foreach (ODR_FRONTEND_BUNDLE IN LISTS ODR_FRONTEND_BUNDLES)
    list(APPEND ODR_FRONTEND_BUNDLE_PATHS "${ODR_FRONTEND_BUNDLE_DIRECTORY}/${ODR_FRONTEND_BUNDLE}.js")
endforeach ()
foreach (ODR_FRONTEND_STYLE IN LISTS ODR_FRONTEND_STYLES)
    list(APPEND ODR_FRONTEND_BUNDLE_PATHS "${ODR_FRONTEND_BUNDLE_DIRECTORY}/${ODR_FRONTEND_STYLE}.css")
endforeach ()
file(GLOB_RECURSE ODR_FRONTEND_SOURCES CONFIGURE_DEPENDS
        "${ODR_FRONTEND_DIRECTORY}/src/*.js" "${ODR_FRONTEND_DIRECTORY}/src/*.ts"
        "${ODR_FRONTEND_DIRECTORY}/styles/*.css")
add_custom_command(
        OUTPUT ${ODR_FRONTEND_BUNDLE_PATHS}
        COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT_DIR=${ODR_FRONTEND_BUNDLE_DIRECTORY}"
        "-DESBUILD=${ODR_ESBUILD_PROGRAM}"
        "-DMINIFY=${ODR_FRONTEND_MINIFY}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/frontend/cmake/bundles.cmake"
        DEPENDS ${ODR_FRONTEND_SOURCES}
        "${CMAKE_CURRENT_SOURCE_DIR}/frontend/cmake/esbuild.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/frontend/cmake/bundles.cmake"
        COMMENT "Bundling the html frontend"
        VERBATIM
)
# Built ahead of the libraries that embed them, which would else each run the
# command, at once under make.
add_custom_target(odr_frontend DEPENDS ${ODR_FRONTEND_BUNDLE_PATHS})
# The page module needs emscripten, so only the wasm build makes it. Another
# build takes the file the release of its version carries, or goes without:
# its pages then mark a formula stale rather than compute it.
set(ODR_PAGE_MODULE_PATH "${ODR_PAGE_MODULE}")
set(ODR_PAGE_MODULE_DEPENDS "")
if (ODR_PAGE_MODULE_PATH STREQUAL "" AND ODR_WASM)
    set(ODR_PAGE_MODULE_PATH "${CMAKE_CURRENT_BINARY_DIR}/wasm/page/odr-page.js")
    set(ODR_PAGE_MODULE_DEPENDS odr_page_wasm)
endif ()
if (NOT ODR_PAGE_MODULE_PATH STREQUAL "")
    list(APPEND ODR_PAGE_MODULE_DEPENDS "${ODR_PAGE_MODULE_PATH}")
endif ()
# A `;` in a `-D` argument would split it into several, so the list travels
# joined.
string(JOIN "|" ODR_FRONTEND_ASSETS_ARGUMENT ${ODR_FRONTEND_BUNDLE_PATHS})
# Writes @p header with @p page_module, which may be empty. The rest of the
# arguments are what the header depends on beside the assets.
function(odr_frontend_assets_header header page_module)
    add_custom_command(
            OUTPUT "${header}"
            COMMAND "${CMAKE_COMMAND}"
            "-DASSETS=${ODR_FRONTEND_ASSETS_ARGUMENT}"
            "-DOUTPUT=${header}"
            "-DPAGE_MODULE=${page_module}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/frontend/cmake/assets.cmake"
            DEPENDS odr_frontend ${ODR_FRONTEND_BUNDLE_PATHS} ${ARGN}
            "${CMAKE_CURRENT_SOURCE_DIR}/frontend/cmake/assets.cmake"
            COMMENT "Embedding the html frontend assets"
            VERBATIM
    )
endfunction()
odr_frontend_assets_header("${ODR_FRONTEND_ASSETS_HEADER}"
        "${ODR_PAGE_MODULE_PATH}" ${ODR_PAGE_MODULE_DEPENDS})

set(ODR_SOURCE_FILES
        "src/odr/archive.cpp"
        "src/odr/document.cpp"
        "src/odr/document_element.cpp"
        "src/odr/error_code.cpp"
        "src/odr/exceptions.cpp"
        "src/odr/file.cpp"
        "src/odr/filesystem.cpp"
        "src/odr/font.cpp"
        "src/odr/html.cpp"
        "src/odr/logger.cpp"
        "src/odr/odr.cpp"
        "src/odr/pdf.cpp"
        "src/odr/quantity.cpp"
        "src/odr/sheet_position.cpp"
        "src/odr/style.cpp"
        "src/odr/table_dimension.cpp"
        "src/odr/table_position.cpp"
        "src/odr/text.cpp"

        "src/odr/internal/encoding/detect.cpp"
        "src/odr/internal/encoding/detect_data.cpp"
        "src/odr/internal/encoding/encoding_data.cpp"
        "src/odr/internal/encoding/text_encoding_table.cpp"
        "src/odr/internal/encoding/transcode.cpp"
        "src/odr/internal/file_type_table.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/src/odr/internal/git_info.cpp"
        "src/odr/internal/magic.cpp"
        "src/odr/internal/open_strategy.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/src/odr/internal/project_info.cpp"

        "src/odr/internal/cfb/cfb_archive.cpp"
        "src/odr/internal/cfb/cfb_file.cpp"
        "src/odr/internal/cfb/cfb_impl.cpp"
        "src/odr/internal/cfb/cfb_util.cpp"
        "src/odr/internal/cfb/cfb_writer.cpp"

        "src/odr/internal/common/document.cpp"
        "src/odr/internal/common/edit_replay.cpp"
        "src/odr/internal/common/edit_transform.cpp"
        "src/odr/internal/common/file.cpp"
        "src/odr/internal/common/filesystem.cpp"
        "src/odr/internal/common/image_description.cpp"
        "src/odr/internal/common/image_file.cpp"
        "src/odr/internal/common/list_numbering.cpp"
        "src/odr/internal/common/media_file.cpp"
        "src/odr/internal/common/path.cpp"
        "src/odr/internal/common/pen_stroke.cpp"
        "src/odr/internal/common/random.cpp"
        "src/odr/internal/common/sheet_cell_source.cpp"
        "src/odr/internal/common/sheet_dependencies.cpp"
        "src/odr/internal/common/sheet_edits.cpp"
        "src/odr/internal/common/sheet_recalculation.cpp"
        "src/odr/internal/common/style.cpp"
        "src/odr/internal/common/table_cursor.cpp"
        "src/odr/internal/common/table_range.cpp"
        "src/odr/internal/common/temporary_file.cpp"
        "src/odr/internal/common/text_cursor.cpp"

        "src/odr/internal/crypto/crypto_util.cpp"

        "src/odr/internal/csv/csv_document.cpp"
        "src/odr/internal/csv/csv_file.cpp"
        "src/odr/internal/csv/csv_util.cpp"

        "src/odr/internal/deflate/deflate_util.cpp"

        "src/odr/internal/formula/formula_ast.cpp"
        "src/odr/internal/formula/formula_dependencies.cpp"
        "src/odr/internal/formula/formula_evaluator.cpp"
        "src/odr/internal/formula/formula_function_names.cpp"
        "src/odr/internal/formula/formula_functions.cpp"
        "src/odr/internal/formula/formula_functions_date.cpp"
        "src/odr/internal/formula/formula_functions_logic.cpp"
        "src/odr/internal/formula/formula_functions_lookup.cpp"
        "src/odr/internal/formula/formula_functions_math.cpp"
        "src/odr/internal/formula/formula_functions_text.cpp"
        "src/odr/internal/formula/formula_localize.cpp"
        "src/odr/internal/formula/formula_text.cpp"
        "src/odr/internal/formula/formula_parser.cpp"
        "src/odr/internal/formula/formula_value.cpp"
        "src/odr/internal/formula/formula_writer.cpp"
        "src/odr/internal/number_format/calendar_names.cpp"
        "src/odr/internal/number_format/number_format.cpp"

        "src/odr/internal/html/common.cpp"
        "src/odr/internal/html/document.cpp"
        "src/odr/internal/html/edit_session.cpp"
        "src/odr/internal/html/document_style.cpp"
        "src/odr/internal/html/document_element.cpp"
        "src/odr/internal/html/filesystem.cpp"
        "src/odr/internal/html/font_faces.cpp"
        "src/odr/internal/html/font_file.cpp"
        "src/odr/internal/html/frontend.cpp"
        "src/odr/internal/html/html_service.cpp"
        "src/odr/internal/html/html_writer.cpp"
        "src/odr/internal/html/image_file.cpp"
        "src/odr/internal/html/media_file.cpp"
        "src/odr/internal/html/pdf_file.cpp"
        "src/odr/internal/html/sheet.cpp"
        "src/odr/internal/html/style_registry.cpp"
        "src/odr/internal/html/text_file.cpp"
        "src/odr/internal/html/xml_file.cpp"

        "src/odr/internal/iwork/iwork_archive.cpp"
        "src/odr/internal/iwork/iwork_crypto.cpp"
        "src/odr/internal/iwork/iwork_document.cpp"
        "src/odr/internal/iwork/iwork_element_registry.cpp"
        "src/odr/internal/iwork/iwork_file.cpp"
        "src/odr/internal/iwork/iwork_parser.cpp"
        "src/odr/internal/iwork/iwork_protobuf.cpp"
        "src/odr/internal/iwork/iwork_snappy.cpp"
        "src/odr/internal/iwork/iwork_table.cpp"
        "src/odr/internal/iwork/iwork_text.cpp"

        "src/odr/internal/json/json_file.cpp"
        "src/odr/internal/json/json_util.cpp"

        "src/odr/internal/libarchive/libarchive_archive.cpp"
        "src/odr/internal/libarchive/libarchive_file.cpp"

        "src/odr/internal/markdown/markdown_document.cpp"
        "src/odr/internal/markdown/markdown_element_registry.cpp"
        "src/odr/internal/markdown/markdown_file.cpp"
        "src/odr/internal/markdown/markdown_parser.cpp"
        "src/odr/internal/markdown/markdown_style.cpp"
        "src/odr/internal/markdown/markdown_tree_edit.cpp"
        "src/odr/internal/markdown/markdown_writer.cpp"

        "src/odr/internal/odf/odf_blank.cpp"
        "src/odr/internal/odf/odf_chart.cpp"
        "src/odr/internal/odf/odf_crypto.cpp"
        "src/odr/internal/odf/odf_document.cpp"
        "src/odr/internal/odf/odf_element_registry.cpp"
        "src/odr/internal/odf/odf_enhanced_geometry.cpp"
        "src/odr/internal/odf/odf_file.cpp"
        "src/odr/internal/odf/odf_flat_file.cpp"
        "src/odr/internal/odf/odf_geometry.cpp"
        "src/odr/internal/odf/odf_list.cpp"
        "src/odr/internal/odf/odf_manifest.cpp"
        "src/odr/internal/odf/odf_meta.cpp"
        "src/odr/internal/odf/odf_number_format.cpp"
        "src/odr/internal/odf/odf_parser.cpp"
        "src/odr/internal/odf/odf_sheet_references.cpp"
        "src/odr/internal/odf/odf_slide_layout.cpp"
        "src/odr/internal/odf/odf_style.cpp"
        "src/odr/internal/odf/odf_table.cpp"

        "src/odr/internal/oldms/text/doc_crypto.cpp"
        "src/odr/internal/oldms/text/doc_document.cpp"
        "src/odr/internal/oldms/text/doc_element_registry.cpp"
        "src/odr/internal/oldms/text/doc_helper.cpp"
        "src/odr/internal/oldms/text/doc_io.cpp"
        "src/odr/internal/oldms/text/doc_parser.cpp"
        "src/odr/internal/oldms/text/doc_style.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_crypto.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_document.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_element_registry.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_io.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_parser.cpp"
        "src/odr/internal/oldms/spreadsheet/xls_style.cpp"
        "src/odr/internal/oldms/presentation/ppt_crypto.cpp"
        "src/odr/internal/oldms/presentation/ppt_document.cpp"
        "src/odr/internal/oldms/presentation/ppt_element_registry.cpp"
        "src/odr/internal/oldms/presentation/ppt_io.cpp"
        "src/odr/internal/oldms/presentation/ppt_parser.cpp"
        "src/odr/internal/oldms/presentation/ppt_style.cpp"
        "src/odr/internal/oldms/oldms_crypto.cpp"
        "src/odr/internal/oldms/oldms_file.cpp"

        "src/odr/internal/ooxml/presentation/ooxml_presentation_document.cpp"
        "src/odr/internal/ooxml/presentation/ooxml_presentation_element_registry.cpp"
        "src/odr/internal/ooxml/presentation/ooxml_presentation_parser.cpp"
        "src/odr/internal/ooxml/presentation/ooxml_presentation_style.cpp"
        "src/odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_document.cpp"
        "src/odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_parser.cpp"
        "src/odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_references.cpp"
        "src/odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_element_registry.cpp"
        "src/odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_style.cpp"
        "src/odr/internal/ooxml/text/ooxml_text_document.cpp"
        "src/odr/internal/ooxml/text/ooxml_text_element_registry.cpp"
        "src/odr/internal/ooxml/text/ooxml_text_list.cpp"
        "src/odr/internal/ooxml/text/ooxml_text_parser.cpp"
        "src/odr/internal/ooxml/text/ooxml_text_style.cpp"
        "src/odr/internal/ooxml/ooxml_blank.cpp"
        "src/odr/internal/ooxml/ooxml_crypto.cpp"
        "src/odr/internal/ooxml/ooxml_file.cpp"
        "src/odr/internal/ooxml/ooxml_geometry.cpp"
        "src/odr/internal/ooxml/ooxml_meta.cpp"
        "src/odr/internal/ooxml/ooxml_util.cpp"

        "src/odr/internal/pdf/pdf_afm.cpp"
        "src/odr/internal/pdf/pdf_afm_data.cpp"
        "src/odr/internal/pdf/pdf_annotation.cpp"
        "src/odr/internal/pdf/pdf_ccitt.cpp"
        "src/odr/internal/pdf/pdf_cid.cpp"
        "src/odr/internal/pdf/pdf_cid_data.cpp"
        "src/odr/internal/pdf/pdf_cmap.cpp"
        "src/odr/internal/pdf/pdf_cmap_parser.cpp"
        "src/odr/internal/pdf/pdf_color.cpp"
        "src/odr/internal/pdf/pdf_document.cpp"
        "src/odr/internal/pdf/pdf_document_parser.cpp"
        "src/odr/internal/pdf/pdf_encoding.cpp"
        "src/odr/internal/pdf/pdf_encoding_data.cpp"
        "src/odr/internal/pdf/pdf_encryption.cpp"
        "src/odr/internal/pdf/pdf_file.cpp"
        "src/odr/internal/pdf/pdf_file_object.cpp"
        "src/odr/internal/pdf/pdf_file_parser.cpp"
        "src/odr/internal/pdf/pdf_filter.cpp"
        "src/odr/internal/pdf/pdf_function.cpp"
        "src/odr/internal/pdf/pdf_image.cpp"
        "src/odr/internal/pdf/pdf_jbig2.cpp"
        "src/odr/internal/pdf/pdf_jpeg.cpp"
        "src/odr/internal/pdf/pdf_jpx.cpp"
        "src/odr/internal/pdf/pdf_graphics_operator_parser.cpp"
        "src/odr/internal/pdf/pdf_graphics_state.cpp"
        "src/odr/internal/pdf/pdf_object.cpp"
        "src/odr/internal/pdf/pdf_object_parser.cpp"
        "src/odr/internal/pdf/pdf_page_extractor.cpp"
        "src/odr/internal/pdf/pdf_pages.cpp"
        "src/odr/internal/pdf/pdf_text.cpp"
        "src/odr/internal/pdf/pdf_shading.cpp"
        "src/odr/internal/pdf/pdf_writer.cpp"

        "src/odr/internal/png/png_util.cpp"

        "src/odr/internal/font/cff_builder.cpp"
        "src/odr/internal/font/cff_font.cpp"
        "src/odr/internal/font/cff_standard_strings.cpp"
        "src/odr/internal/font/cff_transform.cpp"
        "src/odr/internal/font/type1_charstring.cpp"
        "src/odr/internal/font/type1_crypt.cpp"
        "src/odr/internal/font/type1_font.cpp"
        "src/odr/internal/font/type1_transform.cpp"
        "src/odr/internal/font/sfnt_font.cpp"
        "src/odr/internal/font/sfnt_transform.cpp"
        "src/odr/internal/font/font_file.cpp"

        "src/odr/internal/rtf/rtf_document.cpp"
        "src/odr/internal/rtf/rtf_element_registry.cpp"
        "src/odr/internal/rtf/rtf_file.cpp"
        "src/odr/internal/rtf/rtf_parser.cpp"
        "src/odr/internal/rtf/rtf_state.cpp"
        "src/odr/internal/rtf/rtf_tokenizer.cpp"

        "src/odr/internal/svg/svg_file.cpp"
        "src/odr/internal/svg/svg_writer.cpp"

        "src/odr/internal/svm/svm_file.cpp"
        "src/odr/internal/svm/svm_format.cpp"
        "src/odr/internal/svm/svm_to_svg.cpp"

        "src/odr/internal/text/text_file.cpp"

        "src/odr/internal/util/byte_util.cpp"
        "src/odr/internal/util/color_util.cpp"
        "src/odr/internal/util/document_util.cpp"
        "src/odr/internal/util/byte_stream_util.cpp"
        "src/odr/internal/util/byte_string.cpp"
        "src/odr/internal/util/file_util.cpp"
        "src/odr/internal/util/hash_util.cpp"
        "src/odr/internal/util/locale_util.cpp"
        "src/odr/internal/util/lowercase_table.cpp"
        "src/odr/internal/util/number_util.cpp"
        "src/odr/internal/util/odr_meta_util.cpp"
        "src/odr/internal/util/stream_util.cpp"
        "src/odr/internal/util/string_util.cpp"

        "src/odr/internal/xml/xml_file.cpp"
        "src/odr/internal/xml/xml_util.cpp"

        "src/odr/internal/zip/zip_archive.cpp"
        "src/odr/internal/zip/zip_exceptions.cpp"
        "src/odr/internal/zip/zip_file.cpp"
        "src/odr/internal/zip/zip_util.cpp"
)

function(odr_configure_library target generated)
    target_include_directories(${target}
            PUBLIC
            src
            ${CMAKE_CURRENT_BINARY_DIR}/src
            PRIVATE
            "${generated}"
    )
    target_link_libraries(${target}
            PRIVATE
            pugixml::pugixml
            md4c::md4c
            miniz::miniz
            botan::botan
            fmt::fmt
            nlohmann_json::nlohmann_json
            openjp2
            JPEG::JPEG
            utf8::cpp
            LibArchive::LibArchive
    )
    # pugixml is linked PRIVATE, but the installed internal headers expose its
    # types - so a consumer of those needs the same layout. `cpp_info.defines`
    # in conanfile.py is the same thing for the conan package.
    target_compile_definitions(${target} INTERFACE PUGIXML_COMPACT)
endfunction()

add_library(odr ${ODR_SOURCE_FILES} "${ODR_FRONTEND_ASSETS_HEADER}")
add_dependencies(odr odr_frontend)
set_target_properties(odr PROPERTIES OUTPUT_NAME odr)
odr_configure_library(odr "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The library again at `-Oz`, for `wasm/page`. The linker keeps only what
# the page module calls. `-Oz` is 30% smaller than `-O2` and about 20%
# slower, which an edit does not notice (`docs/design/spreadsheet-editing.md`).
# It embeds no page module, because the module links it.
#
# The formula code is `odr_formula_oz`, built with `-fno-exceptions`, so a
# `throw` or a `catch` in it fails the build
# (`docs/design/spreadsheet-editing.md` decision 5). `odr_oz` is the rest.
if (ODR_WASM)
    set(ODR_OZ_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated-oz")
    set(ODR_OZ_FRONTEND_ASSETS_HEADER
            "${ODR_OZ_GENERATED}/odr/internal/html/frontend_assets.hpp")
    odr_frontend_assets_header("${ODR_OZ_FRONTEND_ASSETS_HEADER}" "")
    set(ODR_OZ_SOURCE_FILES ${ODR_SOURCE_FILES})
    list(FILTER ODR_OZ_SOURCE_FILES EXCLUDE REGEX "/internal/formula/")
    add_library(odr_oz STATIC ${ODR_OZ_SOURCE_FILES} "${ODR_OZ_FRONTEND_ASSETS_HEADER}")
    add_dependencies(odr_oz odr_frontend)
    odr_configure_library(odr_oz "${ODR_OZ_GENERATED}")
    target_compile_options(odr_oz PRIVATE -Oz -flto)

    set(ODR_FORMULA_OZ_SOURCE_FILES ${ODR_SOURCE_FILES})
    list(FILTER ODR_FORMULA_OZ_SOURCE_FILES INCLUDE REGEX "/internal/formula/")
    add_library(odr_formula_oz STATIC ${ODR_FORMULA_OZ_SOURCE_FILES})
    odr_configure_library(odr_formula_oz "${ODR_OZ_GENERATED}")
    target_link_libraries(odr_formula_oz PRIVATE odr_oz)
    target_compile_options(odr_formula_oz PRIVATE -Oz -flto -fno-exceptions)
endif ()

if (ODR_WITH_HTTP_SERVER)
    find_package(httplib REQUIRED)
    target_sources(odr
            PRIVATE
            "src/odr/http_server.cpp"
    )
    target_link_libraries(odr
            PRIVATE
            httplib::httplib
    )
    target_compile_definitions(odr
            PRIVATE
            ODR_WITH_HTTP_SERVER
    )
endif ()

configure_file("src/odr/internal/project_info.cpp.in" "src/odr/internal/project_info.cpp")

# `check_git` only exists when the watcher above ran
if (ODR_GIT_WATCHED)
    add_dependencies(odr check_git)
endif ()

if (ODR_CLI)
    add_subdirectory("cli")
endif ()

if (ODR_PYTHON)
    add_subdirectory("python")
endif ()

if (ODR_JNI)
    add_subdirectory("jni")
endif ()

if (ODR_APPLE)
    add_subdirectory("apple")
endif ()

if (ODR_WASM)
    add_subdirectory("wasm")
endif ()

if (ODR_TEST)
    add_subdirectory("test")
endif ()

if (NOT ODR_WITH_HTTP_SERVER)
    # Don't ship the public header for an API that wasn't built.
    set(ODR_HEADER_EXCLUDE PATTERN "http_server.hpp" EXCLUDE)
endif ()
install(
        DIRECTORY src/ "${CMAKE_CURRENT_BINARY_DIR}/src/"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        FILES_MATCHING PATTERN "*.hpp"
        ${ODR_HEADER_EXCLUDE}
)
set(ODR_INSTALL_TARGETS odr)
if (ODR_CLI)
    list(APPEND ODR_INSTALL_TARGETS meta translate back_translate)
    if (ODR_WITH_HTTP_SERVER)
        list(APPEND ODR_INSTALL_TARGETS server)
    endif ()
endif ()
install(
        TARGETS ${ODR_INSTALL_TARGETS}
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        BUNDLE DESTINATION "${CMAKE_INSTALL_BINDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)
