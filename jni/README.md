# odr-core-java — JNI bindings for OpenDocument.core

Decode office documents (ODF, OOXML, legacy MS binary, PDF, CSV, ...) and
render them to HTML from Java (package `app.opendocument.core`).

```java
import app.opendocument.core.*;

DecodedFile file = Odr.open("/path/to/document.odt");
HtmlService service = Html.translate(file, new HtmlConfig());
Html html = service.bringOffline("output-dir");
for (HtmlPage page : html.pages()) {
    System.out.println(page.name + " " + page.path);
}
```

The native library loads from `java.library.path` as `odr_jni`
(`libodr_jni.so` or `libodr_jni.dylib`). The system property
`app.opendocument.core.library` overrides it with an absolute path. The
renderer's CSS and JS are part of it, so there is no runtime data.

- Handle-backed objects (`DecodedFile`, `Document`, `Element`,
  `HtmlService`, ...) own native memory and free it on garbage collection.
  Use `close()` or try-with-resources to release a large object early.
- The C++ `HtmlConfig::resource_locator` callback is not exposed. The standard
  resource locator is always used.
- `HttpServer` is available when the native library was built with the HTTP
  server (`Odr.hasHttpServer()`).

## Maven

The Java classes are published as `app.opendocument:odr-core-java` to Maven
Central and to
[GitHub Packages](https://github.com/orgs/opendocument-app/packages?repo_name=OpenDocument.core)
on release. The artifact holds only the Java API. Build the native `odr_jni`
library for your platform (below) and provide it at runtime. On android use
`app.opendocument:odr-core-android` instead, which carries the native library
for every ABI ([`../android`](../android/README.md)).

```gradle
repositories {
    mavenCentral()
}

dependencies {
    implementation "app.opendocument:odr-core-java:<version>"
}
```

Prefer Central. GitHub Packages needs a token with `read:packages` even for a
public package.

`jni/mvnw --file jni/pom.xml verify` builds the jar plus the sources and
javadoc jars in `jni/target/`. The `central` profile adds the PGP signatures
and the POM entries Central requires, so it is off the default build.

## Building

The bindings are part of the main CMake build, toggled by `ODR_JNI`. The jar
needs a JDK 17 or newer:

```bash
conan install . -o '&:with_jni=True' --build missing
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=conan_toolchain.cmake -DODR_JNI=ON -DODR_TEST=ON
cmake --build build --target odr_jni odr_java odr_java_tests
(cd build/jni && ctest)
```

This produces `build/jni/libodr_jni.dylib` (or `.so`) and
`build/jni/odr-core-java.jar`. `jni/CMakeLists.txt` also configures standalone
against an installed `odrcore` package. `ODR_JNI_JAR=OFF` builds the native
library alone and needs no JDK; the AAR build uses it.
