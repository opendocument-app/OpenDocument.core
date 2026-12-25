### Build and packaging

- The scripts and stylesheets of the pages are bundled and minified, the scripts
  to less than half their size. Configuring downloads esbuild for it, about
  4 MB, pinned by hash. A build without a network names one with `ODR_ESBUILD`.
  `ODR_FRONTEND_MINIFY=OFF` leaves both readable.
- With `HtmlConfig::embed_shipped_resources` off, the text editor is
  `document-editor.js`, which was `document.js`, and the sheet editor
  `sheet-editor.js`, which was `sheet-editing.js`. `blocks.js` is part of
  `search.js`, and `highlight.js` of `editing.js`.
