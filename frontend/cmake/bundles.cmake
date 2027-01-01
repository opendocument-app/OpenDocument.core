# Builds the scripts and stylesheets of the pages out of `frontend/`: a script
# `<name>.js` bundled from `src/<name>` or `src/<name>/index`, a stylesheet from
# `styles/<name>.css`. Included, it names them; run in script mode, it writes
# them:
#   cmake -DOUTPUT_DIR=<dir> [-DESBUILD=<esbuild>] [-DMINIFY=OFF] \
#         -P frontend/cmake/bundles.cmake

set(ODR_FRONTEND_BUNDLES
        "base"
        "document-editor"
        "document-view"
        "editing"
        "fonts"
        "host-bridge"
        "pagination"
        "pdf-annotation"
        "presentation"
        "read-aloud"
        "search"
        "sheet-editor"
        "spreadsheet"
        "text"
        "text-scale"
        "viewport"
)

set(ODR_FRONTEND_STYLES
        "document"
        "document-dark"
        "spreadsheet"
        "spreadsheet-dark"
        "text"
        "text-dark"
        "xml"
        "xml-dark"
        "filesystem"
        "filesystem-dark"
        "media"
        "search"
        "search-dark"
        "pdf-annotation"
)

if (NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    return()
endif ()

cmake_minimum_required(VERSION 3.20)

if (NOT DEFINED OUTPUT_DIR)
    message(FATAL_ERROR "OUTPUT_DIR is required")
endif ()
if (NOT DEFINED ESBUILD)
    set(ESBUILD "")
endif ()
if (NOT DEFINED MINIFY)
    set(MINIFY ON)
endif ()

include("${CMAKE_CURRENT_LIST_DIR}/esbuild.cmake")
odr_find_esbuild(ESBUILD "${ESBUILD}" "${OUTPUT_DIR}")

set(_arguments "")
foreach (_bundle IN LISTS ODR_FRONTEND_BUNDLES)
    list(APPEND _arguments "${_bundle}=./src/${_bundle}")
endforeach ()
foreach (_style IN LISTS ODR_FRONTEND_STYLES)
    list(APPEND _arguments "${_style}=./styles/${_style}.css")
endforeach ()
if (MINIFY)
    list(APPEND _arguments "--minify")
endif ()

# The WebView an Android 8 device came with. A browser rather than an `es`
# version, or minifying writes css it does not know.
execute_process(
        COMMAND "${ESBUILD}" ${_arguments} --bundle --format=iife
        --target=chrome58,safari11 --log-level=warning "--outdir=${OUTPUT_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
        RESULT_VARIABLE _result)
if (NOT _result EQUAL 0)
    message(FATAL_ERROR "esbuild failed: ${_result}")
endif ()
