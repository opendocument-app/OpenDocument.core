find_package(GTest REQUIRED)

include(GoogleTest REQUIRED)

# The inputs and the reference output, pinned in `data.cmake` and fetched by
# `../cmake/test_data.cmake` — they used to be git submodules, see that file.
#
# Opt in: `ODR_TEST_FETCH_DATA` is off by default, because building `odr_test`
# does not require the data and several gigabytes is not something to download
# because someone turned tests on.
set(ODR_TEST_DATA_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../cmake/test_data.cmake")
if (ODR_TEST_FETCH_DATA)
    include("${ODR_TEST_DATA_SCRIPT}")
endif ()
add_custom_target(update_test_data
        COMMAND "${CMAKE_COMMAND}" -DODR_TEST_DATA_UPDATE=ON -P "${ODR_TEST_DATA_SCRIPT}"
        COMMENT "Moving test/data onto the revisions pinned in test/data.cmake")

set(ODR_TEST_DATA_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/data")
configure_file("src/test_info.cpp.in" "src/test_info.cpp")

enable_testing()
add_executable(odr_test
        "src/test_main.cpp"

        "src/test_util.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/src/test_info.cpp"

        "src/cell_value_test.cpp"
        "src/document_create_test.cpp"
        "src/document_structure_test.cpp"
        "src/document_edit_test.cpp"
        "src/document_restore_test.cpp"
        "src/html_edit_session_test.cpp"
        "src/sheet_past_content_test.cpp"
        "src/document_list_test.cpp"
        "src/enum_ordinals_test.cpp"
        "src/error_code_test.cpp"
        "src/document_test.cpp"
        "src/file_test.cpp"
        "src/html_output_test.cpp"
        "src/html_test.cpp"
        "src/image_description_test.cpp"
        "src/logger_test.cpp"
        "src/malformed_corpus_test.cpp"
        "src/odr_test.cpp"
        "src/pdf_annotate_test.cpp"
        "src/pdf_document_test.cpp"
        "src/quantity_test.cpp"
        "src/save_corpus_test.cpp"
        "src/formula_corpus_test.cpp"
        "src/sheet_dependencies_test.cpp"
        "src/sheet_recalculation_test.cpp"
        "src/table_position_test.cpp"
        "src/text_test.cpp"

        "src/internal/html/common_test.cpp"
        "src/internal/html/document_style_test.cpp"
        "src/internal/html/font_faces_test.cpp"
        "src/internal/html/presentation_test.cpp"
        "src/internal/html/html_export_test.cpp"
        "src/internal/html/image_file_test.cpp"
        "src/internal/html/media_file_test.cpp"

        "src/internal/magic_test.cpp"

        "src/internal/cfb/cfb_archive_test.cpp"

        "src/internal/common/edit_replay_test.cpp"
        "src/internal/common/edit_transform_test.cpp"
        "src/internal/common/element_registry_test.cpp"
        "src/internal/common/filesystem_test.cpp"
        "src/internal/common/list_numbering_test.cpp"
        "src/internal/common/path_test.cpp"
        "src/internal/common/table_cursor_test.cpp"
        "src/internal/common/sheet_cell_source_test.cpp"
        "src/internal/common/table_range_test.cpp"
        "src/internal/common/text_cursor_test.cpp"

        "src/internal/crypto/crypto_util_test.cpp"

        "src/internal/csv/csv_file_test.cpp"
        "src/internal/deflate/deflate_util_test.cpp"
        "src/internal/encoding/text_encoding_test.cpp"
        "src/internal/formula/formula_evaluator_test.cpp"
        "src/internal/formula/formula_functions_date_test.cpp"
        "src/internal/formula/formula_functions_lookup_test.cpp"
        "src/internal/formula/formula_functions_math_test.cpp"
        "src/internal/formula/formula_functions_text_test.cpp"
        "src/internal/formula/formula_parser_test.cpp"
        "src/internal/formula/formula_recalculator_test.cpp"
        "src/internal/formula/formula_writer_test.cpp"
        "src/internal/number_format/number_format_test.cpp"
        "src/internal/odf/odf_number_format_test.cpp"
        "src/internal/svg/svg_file_test.cpp"
        "src/internal/svg/svg_writer_test.cpp"
        "src/internal/xml/xml_file_test.cpp"
        "src/internal/xml/xml_util_test.cpp"
        "src/internal/json/json_file_test.cpp"

        "src/internal/libarchive/libarchive_archive_test.cpp"

        "src/internal/markdown/markdown_edit_test.cpp"
        "src/internal/markdown/markdown_file_test.cpp"
        "src/internal/markdown/markdown_writer_test.cpp"

        "src/internal/iwork/iwork_archive_test.cpp"
        "src/internal/iwork/iwork_crypto_test.cpp"
        "src/internal/iwork/iwork_protobuf_test.cpp"
        "src/internal/iwork/iwork_snappy_test.cpp"
        "src/internal/iwork/keynote_test.cpp"
        "src/internal/iwork/numbers_test.cpp"
        "src/internal/iwork/pages_test.cpp"

        "src/internal/rtf/rtf_document_test.cpp"
        "src/internal/rtf/rtf_tokenizer_test.cpp"

        "src/internal/odf/odf_chart_test.cpp"
        "src/internal/odf/odf_crypto_test.cpp"
        "src/internal/odf/odf_enhanced_geometry_test.cpp"
        "src/internal/odf/odf_field_test.cpp"
        "src/internal/odf/odf_fill_test.cpp"
        "src/internal/odf/odf_flat_file_test.cpp"
        "src/internal/odf/odf_fontwork_test.cpp"
        "src/internal/odf/odf_legacy_body_test.cpp"
        "src/internal/odf/odf_frame_side_test.cpp"
        "src/internal/odf/odf_frame_test.cpp"
        "src/internal/odf/odf_geometry_test.cpp"
        "src/internal/odf/odf_master_page_test.cpp"
        "src/internal/odf/odf_numbering_test.cpp"
        "src/internal/odf/odf_page_background_test.cpp"
        "src/internal/odf/odf_page_layout_test.cpp"
        "src/internal/odf/odf_slide_layout_test.cpp"
        "src/internal/odf/odf_presentation_test.cpp"
        "src/internal/odf/odf_sheet_charts_test.cpp"
        "src/internal/odf/odf_sheet_columns_test.cpp"
        "src/internal/odf/odf_sheet_repeat_test.cpp"
        "src/internal/odf/odf_sheet_rows_test.cpp"
        "src/internal/odf/odf_sheet_stale_test.cpp"
        "src/internal/odf/odf_sheet_uncached_test.cpp"
        "src/internal/odf/odf_sheet_value_test.cpp"
        "src/internal/odf/odf_sheet_style_test.cpp"
        "src/internal/odf/odf_sheet_write_test.cpp"
        "src/internal/odf/odf_stroke_test.cpp"
        "src/internal/odf/odf_white_space_test.cpp"
        "src/internal/odf/odf_table_test.cpp"
        "src/internal/odf/odf_text_spaces_test.cpp"

        "src/internal/oldms/doc_test.cpp"
        "src/internal/oldms/encryption_test.cpp"
        "src/internal/oldms/ppt_test.cpp"
        "src/internal/oldms/xls_test.cpp"

        "src/internal/ooxml/ooxml_crypto_test.cpp"
        "src/internal/ooxml/ooxml_namespace_test.cpp"
        "src/internal/ooxml/ooxml_presentation_slides_test.cpp"
        "src/internal/ooxml/ooxml_presentation_wordart_test.cpp"
        "src/internal/ooxml/ooxml_text_master_page_test.cpp"
        "src/internal/ooxml/ooxml_text_style_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_anchors_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_charts_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_columns_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_merge_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_pivots_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_rows_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_sheets_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_style_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_tables_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_style_write_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_value_test.cpp"
        "src/internal/ooxml/ooxml_spreadsheet_write_test.cpp"
        "src/internal/ooxml/ooxml_util_test.cpp"
        "src/internal/ooxml/ooxml_presentation_style_test.cpp"

        "src/internal/pdf/pdf_annotation.cpp"
        "src/internal/pdf/pdf_page_copier.cpp"
        "src/internal/pdf/pdf_pages.cpp"
        "src/internal/pdf/pdf_ccitt.cpp"
        "src/internal/pdf/pdf_cid.cpp"
        "src/internal/pdf/pdf_cmap.cpp"
        "src/internal/pdf/pdf_color.cpp"
        "src/internal/pdf/pdf_document_parser.cpp"
        "src/internal/pdf/pdf_encoding.cpp"
        "src/internal/pdf/pdf_encryption.cpp"
        "src/internal/pdf/pdf_file.cpp"
        "src/internal/pdf/pdf_file_object.cpp"
        "src/internal/pdf/pdf_file_parser.cpp"
        "src/internal/pdf/pdf_filter.cpp"
        "src/internal/pdf/pdf_font.cpp"
        "src/internal/pdf/pdf_function.cpp"
        "src/internal/pdf/pdf_image.cpp"
        "src/internal/pdf/pdf_jbig2.cpp"
        "src/internal/pdf/pdf_jpeg.cpp"
        "src/internal/pdf/pdf_jpx.cpp"
        "src/internal/util/boxed_test.cpp"
        "src/internal/util/color_util_test.cpp"
        "src/internal/util/lazy_test.cpp"
        "src/internal/util/locale_util_test.cpp"
        "src/internal/util/math_util_test.cpp"
        "src/internal/pdf/pdf_object.cpp"
        "src/internal/pdf/pdf_object_parser.cpp"
        "src/internal/pdf/pdf_page_extractor.cpp"
        "src/internal/pdf/pdf_text.cpp"
        "src/internal/pdf/pdf_shading.cpp"
        "src/internal/pdf/pdf_test_file_builder.cpp"
        "src/internal/pdf/pdf_writer.cpp"

        "src/internal/png/png_util_test.cpp"
        "src/internal/png/png_test_util.cpp"

        "src/internal/font/cff_font.cpp"
        "src/internal/font/type1_charstring.cpp"
        "src/internal/font/type1_crypt.cpp"
        "src/internal/font/type1_font.cpp"
        "src/internal/font/sfnt_font.cpp"
        "src/internal/font/sfnt_transform.cpp"
        "src/internal/font/font_file.cpp"

        "src/internal/svm/svm_test.cpp"

        "src/internal/text/text_file_test.cpp"

        "src/internal/util/map_util_test.cpp"
        "src/internal/util/number_util_test.cpp"
        "src/internal/util/stream_util_test.cpp"
        "src/internal/util/string_util_test.cpp"

        "src/internal/zip/zip_archive_test.cpp"
)
if (ODR_WITH_HTTP_SERVER)
    target_sources(odr_test
            PRIVATE
            "src/http_server_test.cpp"
    )
    # a client to make a request with, so the server can be tested serving one
    find_package(httplib REQUIRED)
    target_link_libraries(odr_test PRIVATE httplib::httplib)
endif ()
target_include_directories(odr_test
        PRIVATE
        "src"
        "../src"
)
target_link_libraries(odr_test
        PRIVATE
        pugixml::pugixml
        miniz::miniz
        botan::botan
        nlohmann_json::nlohmann_json
        GTest::gtest

        odr
)

gtest_add_tests(TARGET odr_test)

# Compile each installed public header independently as a C++20 consumer.
file(GLOB ODR_PUBLIC_HEADERS CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/src/odr/*.hpp")
set(ODR_PUBLIC_HEADER_TESTS)
foreach (header IN LISTS ODR_PUBLIC_HEADERS)
    get_filename_component(name "${header}" NAME)
    if (name STREQUAL "http_server.hpp" AND NOT ODR_WITH_HTTP_SERVER)
        continue()
    endif ()
    set(source "${CMAKE_CURRENT_BINARY_DIR}/public_headers_cpp20/${name}.cpp")
    file(GENERATE OUTPUT "${source}" CONTENT "#include <odr/${name}>\n")
    list(APPEND ODR_PUBLIC_HEADER_TESTS "${source}")
endforeach ()
add_library(odr_public_headers_cpp20 OBJECT ${ODR_PUBLIC_HEADER_TESTS})
target_link_libraries(odr_public_headers_cpp20 PRIVATE odr)
set_target_properties(odr_public_headers_cpp20 PROPERTIES
        UNITY_BUILD OFF
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)
