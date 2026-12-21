# AGENTS.md — JNI bindings

Hand-written JNI bindings for the public C++ API (`src/odr/*.hpp`), Java
package `app.opendocument.core`. They mirror the surface of the python
bindings. `../android` and `../apple` reuse the design below. Build and test
loop: [`README.md`](README.md).

## Layout

| Path | What |
|------|------|
| `src/` | One `jni_*` unit per public-API area. `odr_jni.hpp` (strings, exceptions, handles) and `jni_convert.hpp` (structs and POJOs) are the helpers. |
| `java/` | The Java API. `../android` compiles the same sources into the AAR. It stays java, because `add_jar` has no kotlin toolchain. |
| `tests/` | JUnit 5 suite, run by ctest as `odr_jni_junit`. |
| `testfixtures/` | `TestFiles` and its two documents, shared with the instrumented suite of the AAR. |
| `pom.xml` | The Maven Central and GitHub Packages distribution of the Java classes. Run it through `mvnw`, which pins the Maven version Central's publishing plugin works with. Keep `--release` and `-Xlint` in sync with `CMAKE_JAVA_COMPILE_FLAGS`. |

## Design

- Handle model: a Java wrapper owns a heap-allocated copy of the C++ value
  handle as a `long`. `NativeResource` frees it through a `PhantomReference`
  reaper thread and `AutoCloseable`.
- A handle always points to the base type (`odr::Element`,
  `odr::DecodedFile`). A native of a typed Java class calls `as_paragraph()`
  and so on each time. Never store a typed C++ subobject behind a base-typed
  handle.
- Keep-alive: a navigation result carries an `owner` reference
  (`Element.owner()` is the `Document`), so the GC cannot free the root while
  a handle into it is alive. Closing an owner invalidates its dependents;
  `handle()` checks the owner chain before entering C++. The pdf handles are
  the exception: each shares the parse, so they have no owner.
- GC safety: a native that uses a handle is an instance method of the object
  that owns it, so `this` keeps the wrapper and its owner chain reachable
  during the call. Only factories and `destroy` are static. A static native
  that takes another object's handle is a bug: once `handle()` returns,
  nothing refers to the wrapper, and the reaper may free it during the call.
- A handle in argument position, `a.fooNative(handle(), b.handle())`, needs
  `b.keepAlive()` in a `finally` after the call (see `Html.translate`).
  `keepAlive` stands in for `Reference.reachabilityFence` (API 28).
- A wrapper whose native call can block (`HttpServer.listen`) extends
  `GuardedNativeResource`: `close()` refuses new calls, unblocks and waits for
  the ones in flight before it frees the handle.
- Enums cross as ordinals. The Java constant order must match the C++ enum
  declaration. `-1` encodes an absent `std::optional`.
- Strings go through `odr_jni::to_string` and `to_jstring`. Never use JNI's
  modified-UTF-8 `GetStringUTFChars`.
- Exceptions: every native body runs inside `odr_jni::guarded`. `throw_java`
  names the `OdrException` subclass after `odr::ErrorCode`. A code with no
  class arrives as the base, so the mapping cannot drift.
- `ILogger` is implementable in Java. `JavaLogger` holds a global ref to the
  sink and calls it through the `LoggerBridge` statics. A log call arrives on
  the library's thread, so `ScopedEnv` attaches and detaches it. An exception
  from the sink is cleared, because a logger must not derail the operation it
  reports on.
- Not bound: `HtmlConfig::resource_locator` (a function pointer across JNI).
  A `null` `HtmlConfig.resourcePath` keeps the C++ default, so do not marshal
  it unconditionally.

## Rules

- Mirror the C++ names. An entry point that takes a `Logger` gets an
  overload, for example `Odr.open(path, logger)`.
- New public C++ API: extend the matching `jni_*.cpp` and Java class, and add
  a JUnit test.
- Android API level 26 is the java floor (`minSdk` of OpenDocument.droid).
  Android ships an older `java.*` than `--release 17` accepts, and anything
  newer fails on device only, with `NoClassDefFoundError` or
  `NoSuchMethodError`. Known traps: `java.lang.ref.Cleaner` (API 33, hence
  the reaper), `Reference.reachabilityFence` (API 28), `List.of`, `Set.of`,
  `Map.of` (API 34), `Optional.isEmpty` (API 33), `java.time` (partial on
  26). Desugaring does not cover `java.lang.ref`, and an app cannot shim a
  `java.*` class, so the fix has to happen here. `../android` lints and runs
  the suite on API 26.
- Java follows google-java-format style (2-space indent). No formatter is
  enforced.
- Every test input comes from `testfixtures/.../TestFiles.java`, which uses
  only what API 26 offers. Nothing reads `test/data/`, because an android
  build tree does not have it. Text and CSV stay inline. Do not build the test
  ODT in the test itself: that only proves the library reads back what the
  test wrote.
- Use `127.0.0.1`, not `localhost`, for the HTTP server. The JVM prefers `::1`.
