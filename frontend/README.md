# Page scripts and styles

What the renderer writes into its pages, embedded into the library.

| Path | What |
|---|---|
| `src/` | The scripts. `<name>.js` is bundled from `src/<name>` or `src/<name>/index`. |
| `styles/` | The stylesheets. |
| `page-api.d.ts` | What a page offers its host on `window.odr`. |

A bundle is one feature, and `src/odr/internal/html/frontend.cpp` decides which
view gets which. Bundles share nothing but `window.odr`: what two of them import
is in both.

`cmake/frontend_bundles.cmake` lists both and runs esbuild, a single program that
needs no Node. It bundles, minifies, and rewrites syntax that an old WebView does
not know. It adds no missing browser API.

The checks that run the scripts are in [`test/browser`](../test/browser/README.md).
