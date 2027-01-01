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
what a class starts it registers with its `Context`, which ends it. What the host
calls goes on `context.api`, and what only the other bundles call on
`context.parts`; `odr.ts` types both.

esbuild drops the types without checking them. `npm run check` checks them,
after `npm ci` here, and so does CI.

`test/` holds the unit tests of what needs no page: `npm test`, on Node 22.18 or
later, which runs TypeScript as it is. That is why an import states the `.ts`.

A bundle is one feature, and `src/odr/internal/html/frontend.cpp` decides which
view gets which. `base.js` comes ahead of the first: it has the page lifecycle,
which the others reach through `src/lifecycle.ts`. Of anything else that two of
them import, each has a copy.

`cmake/bundles.cmake` lists the scripts and the stylesheets and runs esbuild, a
single program that needs no Node. It bundles, minifies, and rewrites syntax
that an old WebView does not know. It refuses destructuring, which it cannot
rewrite; `npm run check` does not notice that. It adds no missing browser API
either: `lib` in `tsconfig.json` leaves out what JavaScript got after Chrome 58,
so `npm run check` refuses that, but not a newer DOM call or selector.

The checks that run the scripts are in [`test/browser`](../test/browser/README.md).
