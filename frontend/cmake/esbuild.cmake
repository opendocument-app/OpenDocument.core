# Finds the esbuild that bundles the scripts of the pages: a single program, so
# no build needs Node.

set(ODR_ESBUILD_VERSION "0.28.2")
# `npm view @esbuild/<platform>@<version> dist.integrity`, in hex
set(ODR_ESBUILD_SHA512_darwin-arm64
        "9f82aa90e42badac4725c82333546fc1b8a07d028828956933bc69f8ab318b2512ad17485e7b7bdd586b3c0c747d5e388607e62152a3c4c37d275b798f249593")
set(ODR_ESBUILD_SHA512_darwin-x64
        "baaeacb885983f7eeacc675d04a3f0e501103e2e8788b1ac3bb5269297f2698350dc3fab37ac3a59fc07fa7baa7065d6bdac06c31384ae83b86069c587de5acf")
set(ODR_ESBUILD_SHA512_linux-arm64
        "a56e000b43f78adf1cedda3d315338a79d45cc7cdd33f4d9adeaeeae045c1c9d964dad55435088ab5f319dc7e9049c38a23922659aca5b6c8805604ff768fa52")
set(ODR_ESBUILD_SHA512_linux-x64
        "e314d9af5154992a105b85c85a68addedcd0ad44d933e3773f45d5f3144e298179d177c8ef178ef74fb56d9bcdc3122e7d0f610d0551247e588603d517c03f1d")
set(ODR_ESBUILD_SHA512_win32-arm64
        "3c886112413db8f06579106b404269527ecc06789b6736c6cd858f998df1f98a1583ff79cdb8c1e02c4f3ce43c979b5860ce2631a0ad845f3fd4321f05043259")
set(ODR_ESBUILD_SHA512_win32-x64
        "e5e6e9c6bde758cceb2ffae7508ef9e4992e79ed1b1cbfc6ab459317d96f729bfbdf0029e5ebbc31f0548162bd6e15af6638fbc97f1eb5fffcb48f0d7b2ebde6")

# Sets @p result to the esbuild @p given, or to the pinned one, downloaded into
# @p directory where it is not there yet.
function(odr_find_esbuild result given directory)
    if (NOT given STREQUAL "")
        # it runs in another directory than the one it was named in
        if (NOT IS_ABSOLUTE "${given}")
            message(FATAL_ERROR "ODR_ESBUILD is not an absolute path: ${given}")
        endif ()
        if (NOT EXISTS "${given}")
            message(FATAL_ERROR "no such esbuild: ${given}")
        endif ()
        set(${result} "${given}" PARENT_SCOPE)
        return()
    endif ()

    # not `CMAKE_HOST_SYSTEM_PROCESSOR`, which script mode does not set
    cmake_host_system_information(RESULT _os QUERY OS_NAME)
    cmake_host_system_information(RESULT _processor QUERY OS_PLATFORM)
    string(TOLOWER "${_processor}" _processor)
    if (_processor MATCHES "^(x86_64|amd64)$")
        set(_processor "x64")
    elseif (_processor MATCHES "^(aarch64|arm64)$")
        set(_processor "arm64")
    endif ()
    set(_file "bin/esbuild")
    if (_os MATCHES "^(macOS|Mac OS X|Darwin)$")
        set(_platform "darwin-${_processor}")
    elseif (_os STREQUAL "Windows")
        set(_platform "win32-${_processor}")
        set(_file "esbuild.exe")
    else ()
        string(TOLOWER "${_os}-${_processor}" _platform)
    endif ()
    if (NOT DEFINED ODR_ESBUILD_SHA512_${_platform})
        message(FATAL_ERROR
                "No esbuild is pinned for ${_platform}. Point ODR_ESBUILD at one.")
    endif ()

    set(_directory "${directory}/esbuild-${ODR_ESBUILD_VERSION}-${_platform}")
    set(_program "${_directory}/package/${_file}")
    if (NOT EXISTS "${_program}")
        set(_url "https://registry.npmjs.org/@esbuild/${_platform}/-/${_platform}-${ODR_ESBUILD_VERSION}.tgz")
        set(_archive "${_directory}/esbuild.tgz")
        message(STATUS "Downloading ${_url}")
        file(DOWNLOAD "${_url}" "${_archive}" STATUS _status TLS_VERIFY ON)
        list(GET _status 0 _code)
        if (NOT _code EQUAL 0)
            list(GET _status 1 _reason)
            message(FATAL_ERROR
                    "Cannot download esbuild: ${_reason}. Without a network, point ODR_ESBUILD at one.")
        endif ()
        file(SHA512 "${_archive}" _hash)
        if (NOT _hash STREQUAL "${ODR_ESBUILD_SHA512_${_platform}}")
            file(REMOVE "${_archive}")
            message(FATAL_ERROR "${_url} is not the pinned esbuild")
        endif ()
        file(ARCHIVE_EXTRACT INPUT "${_archive}" DESTINATION "${_directory}")
        file(REMOVE "${_archive}")
    endif ()
    set(${result} "${_program}" PARENT_SCOPE)
endfunction()
