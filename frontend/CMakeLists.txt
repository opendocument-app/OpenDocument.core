# Bundles the scripts and stylesheets of the pages into the build directory, as
# the target `odr_frontend`. Sets `ODR_FRONTEND_BUNDLE_PATHS` to the files.

# Without it, configuring downloads the one `cmake/esbuild.cmake` pins.
set(ODR_ESBUILD "$ENV{ODR_ESBUILD}" CACHE FILEPATH
        "The esbuild that bundles the scripts and stylesheets of the pages")
set(ODR_FRONTEND_MINIFY_DEFAULT ON)
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(ODR_FRONTEND_MINIFY_DEFAULT OFF)
endif ()
option(ODR_FRONTEND_MINIFY "Minify the scripts and stylesheets of the pages" ${ODR_FRONTEND_MINIFY_DEFAULT})

include("cmake/esbuild.cmake")
include("cmake/bundles.cmake")
odr_find_esbuild(ODR_ESBUILD_PROGRAM "${ODR_ESBUILD}" "${CMAKE_CURRENT_BINARY_DIR}")

set(ODR_FRONTEND_BUNDLE_PATHS "")
foreach (ODR_FRONTEND_BUNDLE IN LISTS ODR_FRONTEND_BUNDLES)
    list(APPEND ODR_FRONTEND_BUNDLE_PATHS "${CMAKE_CURRENT_BINARY_DIR}/${ODR_FRONTEND_BUNDLE}.js")
endforeach ()
foreach (ODR_FRONTEND_STYLE IN LISTS ODR_FRONTEND_STYLES)
    list(APPEND ODR_FRONTEND_BUNDLE_PATHS "${CMAKE_CURRENT_BINARY_DIR}/${ODR_FRONTEND_STYLE}.css")
endforeach ()
set(ODR_FRONTEND_BUNDLE_PATHS "${ODR_FRONTEND_BUNDLE_PATHS}" PARENT_SCOPE)

file(GLOB_RECURSE ODR_FRONTEND_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.js" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/*.css")
add_custom_command(
        OUTPUT ${ODR_FRONTEND_BUNDLE_PATHS}
        COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT_DIR=${CMAKE_CURRENT_BINARY_DIR}"
        "-DESBUILD=${ODR_ESBUILD_PROGRAM}"
        "-DMINIFY=${ODR_FRONTEND_MINIFY}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/bundles.cmake"
        DEPENDS ${ODR_FRONTEND_SOURCES}
        "${CMAKE_CURRENT_SOURCE_DIR}/tsconfig.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/esbuild.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/bundles.cmake"
        COMMENT "Bundling the html frontend"
        VERBATIM
)
# Built ahead of the libraries that embed them, which would else each run the
# command, at once under make.
add_custom_target(odr_frontend DEPENDS ${ODR_FRONTEND_BUNDLE_PATHS})
