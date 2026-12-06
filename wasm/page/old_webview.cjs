// Rewrites the page module for a WebView older than Chrome 80 and fails if it
// still has syntax that the WebView cannot parse. emscripten adds its MODULARIZE
// wrapper after the transpile, so that wrapper keeps an optional chain.
//
//   node old_webview.cjs <emscripten>/node_modules/acorn odr-page.js

const fs = require("fs");

const [acornPath, file] = process.argv.slice(2);
const acorn = require(acornPath);

const source = fs
  .readFileSync(file, "utf8")
  .replace(
    "document.currentScript?.src",
    "document.currentScript && document.currentScript.src"
  );
// throws with the position of the first syntax newer than Chrome 74
acorn.parse(source, { ecmaVersion: 2019 });
fs.writeFileSync(file, source);
