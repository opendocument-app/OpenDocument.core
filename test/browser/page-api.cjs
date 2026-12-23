// Checks `page-api.d.ts` against `host-bridge.js`, and the scripts for names
// nothing declares, without a browser:
//   node test/browser/page-api.cjs
// TYPESCRIPT_MODULE points at `typescript` when Node cannot find it.
"use strict";

const fs = require("node:fs");
const path = require("node:path");
const ts = require(process.env.TYPESCRIPT_MODULE || "typescript");

const FRONTEND = path.join(__dirname, "../../frontend");
const DECLARATION = path.join(FRONTEND, "page-api.d.ts");
const BRIDGE = path.join(FRONTEND, "src/host-bridge.js");

/// Declared, but no call of the bridge, and why.
const NOT_CALLED = {
  getViewportRect: "takes an element",
  "chunks.load": "takes an element",
  "pagination.restyle": "takes a function",
  "pagination.refresh":
    "a page API of pagination.md that the bridge leaves out",
  "sheet.cellAt": "answers an element",
  "sheet.positionOf": "takes an element",
  "sheet.pinned": "answers an element",
};

/// The names in `calls`, and the callbacks set on `odr`.
function readBridge() {
  const source = ts.createSourceFile(
    BRIDGE,
    fs.readFileSync(BRIDGE, "utf8"),
    ts.ScriptTarget.Latest,
    true,
    ts.ScriptKind.JS,
  );
  const calls = [];
  const callbacks = [];
  (function visit(node) {
    if (
      ts.isVariableDeclaration(node) &&
      node.name.getText() === "calls" &&
      node.initializer !== undefined &&
      ts.isArrayLiteralExpression(node.initializer)
    ) {
      calls.push(...node.initializer.elements.map((element) => element.text));
    }
    if (
      ts.isBinaryExpression(node) &&
      node.operatorToken.kind === ts.SyntaxKind.EqualsToken &&
      ts.isPropertyAccessExpression(node.left) &&
      node.left.expression.getText() === "odr" &&
      /^on[A-Z]/.test(node.left.name.text)
    ) {
      callbacks.push(node.left.name.text);
    }
    ts.forEachChild(node, visit);
  })(source);
  return { calls, callbacks };
}

/// The functions of `Odr` and of the `Odr*` interfaces it names, as the
/// bridge spells them, and the callbacks.
function readDeclaration(source) {
  const interfaces = new Map();
  source.statements.filter(ts.isInterfaceDeclaration).forEach((each) => {
    interfaces.set(each.name.text, each);
  });
  const functions = [];
  const callbacks = [];
  function read(name, prefix) {
    if (!interfaces.has(name)) {
      return;
    }
    interfaces.get(name).members.forEach((member) => {
      const own = member.name.getText();
      if (ts.isMethodSignature(member)) {
        functions.push(prefix + own);
        return;
      }
      const type = member.type;
      if (prefix === "" && /^on[A-Z]/.test(own)) {
        callbacks.push(own);
      } else if (type !== undefined && ts.isFunctionTypeNode(type)) {
        functions.push(prefix + own);
      } else if (
        prefix === "" &&
        type !== undefined &&
        ts.isTypeReferenceNode(type) &&
        /^Odr[A-Z]/.test(type.typeName.getText())
      ) {
        read(type.typeName.getText(), own + ".");
      }
    });
  }
  read("Odr", "");
  return { functions, callbacks };
}

/// The errors that need no annotations to be one: a name nothing declares, one
/// declared twice, a call with too many arguments.
const CERTAIN = [2300, 2304, 2451, 2552, 2554];

function describe(diagnostic) {
  const text = ts.flattenDiagnosticMessageText(diagnostic.messageText, "\n");
  if (diagnostic.file === undefined) {
    return text;
  }
  const at = diagnostic.file.getLineAndCharacterOfPosition(diagnostic.start);
  return `${path.basename(diagnostic.file.fileName)}:${at.line + 1}: ${text}`;
}

function checkScripts() {
  const scripts = fs
    .readdirSync(path.join(FRONTEND, "src"), { recursive: true })
    .filter((name) => name.endsWith(".js"))
    .map((name) => path.join(FRONTEND, "src", name));
  const program = ts.createProgram(scripts, {
    allowJs: true,
    checkJs: true,
    noEmit: true,
    strict: false,
    target: ts.ScriptTarget.ES2022,
    lib: ["lib.es2022.d.ts", "lib.dom.d.ts", "lib.dom.iterable.d.ts"],
    types: [],
  });
  return (
    ts
      .getPreEmitDiagnostics(program)
      .filter(({ code }) => code < 2000 || CERTAIN.includes(code))
      .map(describe)
      // the page module declares it
      .filter((problem) => !problem.includes("'createOdrPage'"))
  );
}

function main() {
  const program = ts.createProgram([DECLARATION], {
    target: ts.ScriptTarget.ES2022,
    lib: ["lib.es2022.d.ts", "lib.dom.d.ts"],
    strict: true,
    noEmit: true,
    types: [],
  });
  const problems = ts
    .getPreEmitDiagnostics(program)
    .map(describe)
    .concat(checkScripts());

  const bridge = readBridge();
  const declared = readDeclaration(program.getSourceFile(DECLARATION));
  if (bridge.calls.length === 0 || bridge.callbacks.length === 0) {
    problems.push("host-bridge.js: no list of calls, or no callbacks, found");
  }
  function missing(names, among, says) {
    names
      .filter((name) => !among.includes(name))
      .forEach((name) => problems.push(`${name}: ${says}`));
  }
  const exceptions = Object.keys(NOT_CALLED);
  missing(
    bridge.calls,
    declared.functions,
    "a call of the bridge, not declared as a function",
  );
  missing(
    declared.functions,
    bridge.calls.concat(exceptions),
    "declared, but neither a call of the bridge nor an exception here",
  );
  missing(
    exceptions,
    declared.functions,
    "an exception here, but not declared",
  );
  exceptions
    .filter((name) => bridge.calls.includes(name))
    .forEach((name) =>
      problems.push(`${name}: an exception here, but a call of the bridge`),
    );
  missing(
    bridge.callbacks,
    declared.callbacks,
    "forwarded by the bridge, not declared",
  );
  missing(
    declared.callbacks,
    bridge.callbacks,
    "declared, but not forwarded by the bridge",
  );

  problems.forEach((problem) => console.log(`FAIL ${problem}`));
  console.log(
    `page-api.d.ts: ${bridge.calls.length} calls, ${declared.callbacks.length} callbacks, ` +
      `${exceptions.length} exceptions, ${problems.length} problems`,
  );
  process.exitCode = problems.length === 0 ? 0 : 1;
}

main();
