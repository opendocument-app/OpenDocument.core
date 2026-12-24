# Page scripts and styles

What the renderer writes into its pages, embedded into the library.

| Path | What |
|---|---|
| `src/` | The scripts, in TypeScript. `<name>.js` is bundled from `src/<name>` or `src/<name>/index`. |
| `styles/` | The stylesheets. |
| `CMakeLists.txt` | The target `odr_frontend`, which the library is built after. |
| `cmake/` | The scripts a build runs: they find esbuild, bundle, and write the header the library embeds. |
| `page-api.d.ts` | What a page offers its host on `window.odr`. |
| `package.json` | Prettier, for `scripts/format` and the commit hook. A build does not need it. |

A script is modules, and defines a feature that a document installs:
[`page-lifecycle.md`](../docs/design/page-lifecycle.md). State is in classes, and
what a class starts it registers with its `Context`, which ends it. A script not
converted yet ends in `start()` instead. `odr.ts` types `window.odr`, with what
the bundles share on it beside the API.

esbuild drops the types without checking them. `npm run check` checks them,
after `npm ci` here, and so does CI.

`test/` holds the unit tests of what needs no page: `npm test`, on Node 22.18 or
later, which runs TypeScript as it is. That is why an import states the `.ts`.

A bundle is one feature, and `src/odr/internal/html/frontend.cpp` decides which
view gets which. Bundles share nothing but `window.odr`: what two of them import
is in both.

`cmake/bundles.cmake` lists the scripts and the stylesheets and runs esbuild, a
single program that needs no Node. It bundles, minifies, and rewrites syntax
that an old WebView does not know. It adds no missing browser API, and refuses
destructuring, which it cannot rewrite; `npm run check` does not notice that.

The checks that run the scripts are in [`test/browser`](../test/browser/README.md).
