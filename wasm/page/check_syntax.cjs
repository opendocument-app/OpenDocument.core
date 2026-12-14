// Fails where the page module has an operator that Chrome 74 cannot parse.
//
//   node check_syntax.cjs <emscripten>/node_modules/acorn odr-page.js

const fs = require("fs");

const [acornPath, file] = process.argv.slice(2);
const acorn = require(acornPath);

const newer = new Set(["?.", "??", "??=", "||=", "&&="]);
for (const token of acorn.tokenizer(fs.readFileSync(file, "utf8"), {
  ecmaVersion: "latest",
})) {
  const text = token.type.label === "_=" ? token.value : token.type.label;
  if (newer.has(text)) {
    throw new Error(`${file}: \`${text}\` at offset ${token.start}`);
  }
}
