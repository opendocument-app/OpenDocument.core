---
title: C++
description: Add OpenDocument.core to a CMake project.
---

The package is `odrcore`, built with [Conan 2](https://conan.io/) and CMake. A
project that uses it needs C++20. Building the library itself needs a C++23
compiler.

## Add it to a project

Export the recipe from a checkout of the repository, under the version of the
release you checked out:

```bash
git clone --branch v7.16.1 https://github.com/opendocument-app/OpenDocument.core
conan export OpenDocument.core --name odrcore --version 7.16.1
```

Then require it in the `conanfile.txt` of your project:

```ini
[requires]
odrcore/7.16.1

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

Set the recipe option `with_http_server` to `False` to build without
`odr::HttpServer`, and `with_cli` to `False` to leave out the command line
tools.

## Next

[Open a file](/guides/open/), or look up a class in the
[API reference](/cpp/).
