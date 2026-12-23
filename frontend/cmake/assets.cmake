# Generates the header that holds the renderer's stylesheets and scripts as
# `std::string_view`s, one per file.
#
# Run in script mode:
#   cmake -DASSETS=<path|path|…> -DOUTPUT=<header> \
#         [-DPAGE_MODULE=<odr-page.js>] -P frontend/cmake/assets.cmake
#
# `odr_page_js` is the page module of `wasm/page`, and empty where the
# build has none.
#
# Byte arrays avoid MSVC's 16380-byte string-literal limit.

cmake_minimum_required(VERSION 3.15)

if (NOT DEFINED ASSETS OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "ASSETS and OUTPUT are both required")
endif ()

string(REPLACE "|" ";" ASSETS "${ASSETS}")

# Sixteen `'\x..',` in a row: cmake's regex has no `{n}` repetition, and `.`
# stands in for the backslash, which two levels of escaping would eat.
set(_row_pattern "")
foreach (_ RANGE 15)
    string(APPEND _row_pattern "'....',")
endforeach ()

set(_storage "")
set(_views "")

function(embed _name _path)
    file(READ "${_path}" _hex HEX)
    if (_hex STREQUAL "")
        message(FATAL_ERROR "empty frontend asset: ${_path}")
    endif ()

    # A character literal, not an integer: a byte over 0x7f narrows on a
    # platform whose `char` is signed, and a negative one where it is unsigned.
    string(REGEX REPLACE "(..)" "'\\\\x\\1'," _bytes "${_hex}")
    string(REGEX REPLACE "(${_row_pattern})" "\\1\n    " _bytes "${_bytes}")

    string(LENGTH "${_hex}" _hex_length)
    math(EXPR _size "${_hex_length} / 2")
    string(APPEND _storage
            "inline constexpr std::array<char, ${_size}> ${_name}{\n    ${_bytes}\n};\n\n")
    string(APPEND _views
            "inline constexpr std::string_view ${_name}{\n"
            "    storage::${_name}.data(), storage::${_name}.size()};\n")
    set(_storage "${_storage}" PARENT_SCOPE)
    set(_views "${_views}" PARENT_SCOPE)
endfunction()

foreach (_path IN LISTS ASSETS)
    get_filename_component(_asset "${_path}" NAME)
    if (NOT EXISTS "${_path}")
        message(FATAL_ERROR "no such frontend asset: ${_path}")
    endif ()
    string(REGEX REPLACE "\\.|-" "_" _name "${_asset}")
    embed("${_name}" "${_path}")
endforeach ()

if (DEFINED PAGE_MODULE AND NOT PAGE_MODULE STREQUAL "")
    if (NOT EXISTS "${PAGE_MODULE}")
        message(FATAL_ERROR "no such page module: ${PAGE_MODULE}")
    endif ()
    embed(odr_page_js "${PAGE_MODULE}")
else ()
    string(APPEND _views "inline constexpr std::string_view odr_page_js{};\n")
endif ()

set(_content "// Generated from frontend/ by\n\
// frontend/cmake/assets.cmake. Do not edit.\n\
\n\
#pragma once\n\
\n\
#include <array>\n\
#include <string_view>\n\
\n\
namespace odr::internal::html::frontend_assets {\n\
\n\
/// The bytes themselves, which nothing outside this header names.\n\
namespace storage {\n\
\n\
${_storage}} // namespace storage\n\
\n\
${_views}\n\
} // namespace odr::internal::html::frontend_assets\n")

file(WRITE "${OUTPUT}" "${_content}")
