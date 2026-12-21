# AGENTS.md — the android AAR

Packages the JNI bindings (`../jni`) as `app.opendocument:odr-core-android`
and tests android-specific behaviour. Read [`../jni/AGENTS.md`](../jni/AGENTS.md)
first: the java API and its API-26 constraints live there. Build, test and
publish: [`README.md`](README.md).

## What the module checks

Two failure modes exist only on android: a `jni/src` compile error that only
the NDK sees, and a `java.*` API that the JDK has but android's class library
does not. `.github/workflows/android.yml` catches both:

1. Cross compile every ABI.
2. Lint `NewApi` against minSdk 26 over `../jni/java`. This covers the
   `java.*` APIs that desugaring cannot backport (`Cleaner`), but not the
   desugarable ones (`List.of`, `Optional.isEmpty`). It is a filter, not a
   proof.
3. Run the instrumented suite on an API 26 emulator. This is the only check
   that sees what a device sees.

A new binding is covered only once something in `src/androidTest` calls it.

## Rules

- Do not duplicate the java API here. `main` compiles `../jni/java` verbatim,
  so the AAR and the maven jar hold the same classes. Anything android-only
  goes into the `app.opendocument.core.android` package.
- What this module writes is kotlin, what it borrows is java. The kotlin is
  only `src/androidTest`; the module ships no production code of its own.
  Anything a java caller uses keeps its java shape: `@JvmStatic` for a static
  call, `@Throws` for a checked exception.
- Formatting is ktfmt (kotlinlang style) through spotless, the same version
  OpenDocument.droid runs. `.github/workflows/format.yml` checks it.
- `../jni/testfixtures` is shared with the host suite. Its `resources/` sit on
  the androidTest source set as java resources, not assets, because
  `TestFiles` reads them off the classpath.
- `consumer-rules.pro` keeps `app.opendocument.core.**`: JNI resolves the
  classes by name, and R8 cannot see that.
- Central requires sources and javadoc jars, `developers` in the POM and a
  PGP signature per file. Do not drop one. Signing is conditional on
  `signingInMemoryKey`, so `publishToMavenLocal` works without a key.
- `native/` is build output and is never committed. `-Podr.abis=` (empty)
  tells the build the libraries are already there, as in CI.
- Keep AGP and gradle in step with OpenDocument.droid. It is the consumer that
  finds an incompatibility first.
- The manifest declares no permission. What the server needs is the app's
  call, and `README.md` documents it.
