---
title: C++
description: Add OpenDocument.core to a CMake project.
---

The package is `odrcore`, built with [Conan 2](https://conan.io/) and CMake. A
project that uses it needs C++20. Building the library itself needs a C++23
compiler.

## Add it to a project

Export the recipe from a checkout of the repository. `VERSION` is the newest
[release](https://github.com/opendocument-app/OpenDocument.core/releases),
without the `v`:

```bash
git clone --branch vVERSION https://github.com/opendocument-app/OpenDocument.core
conan export OpenDocument.core --name odrcore --version VERSION
```

Then require it in the `conanfile.txt` of your project:

```ini
[requires]
odrcore/VERSION

[generators]
CMakeDeps
CMakeToolchain
```

And link it:

```cmake
find_package(odrcore REQUIRED)
target_link_libraries(app PRIVATE odrcore::odrcore)
```

`conan install . --build=missing -s compiler.cppstd=23` builds the library and
what it depends on.

To compute formulas in an editable spreadsheet page, the build has to embed a
script. Download `odr-page-vVERSION.js` from the release, and set the environment
variable `ODR_PAGE_MODULE` to its absolute path before you run `conan install`.

Set the recipe option `with_http_server` to `False` to build without
`odr::HttpServer`, and `with_cli` to `False` to leave out the command line
tools.

## Next

[Open a file](/guides/open/), or look up a class in the
[API reference](/cpp/).
