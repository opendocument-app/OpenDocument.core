// Writes the Swift API to .api/swift.json. Needs Xcode, but no built framework:
// the symbols are read off the headers and the Swift sources.

import { spawnSync } from "node:child_process";
import {
  existsSync,
  globSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";

const apple = path.resolve("../../apple");
const target = "arm64-apple-macos12";

if (process.platform !== "darwin") {
  const found = existsSync(".api/swift.json")
    ? "using the one in .api"
    : "leaving it out";
  console.log(`the Swift reference needs macOS, ${found}`);
  process.exit(0);
}

function run(...command) {
  const { status, error, stdout, stderr } = spawnSync("xcrun", command, {
    encoding: "utf8",
  });
  if (error) throw error;
  if (status !== 0) {
    console.error(stdout + stderr);
    process.exit(status ?? 1);
  }
  return stdout.trim();
}

const work = mkdtempSync(path.join(tmpdir(), "odr-swift-"));
process.on("exit", () => rmSync(work, { recursive: true, force: true }));
for (const name of [
  "clang",
  "swift",
  "module",
  "OdrCoreObjC.framework/Modules",
]) {
  mkdirSync(path.join(work, name), { recursive: true });
}
symlinkSync(
  path.join(apple, "include/OdrCoreObjC"),
  path.join(work, "OdrCoreObjC.framework/Headers"),
);
symlinkSync(
  path.join(apple, "module.modulemap"),
  path.join(work, "OdrCoreObjC.framework/Modules/module.modulemap"),
);

const sdk = run("--show-sdk-path");
run(
  "swift-symbolgraph-extract",
  "-module-name",
  "OdrCoreObjC",
  "-F",
  work,
  "-sdk",
  sdk,
  "-target",
  target,
  "-minimum-access-level",
  "public",
  "-output-dir",
  path.join(work, "swift"),
);
run(
  "swiftc",
  "-module-name",
  "OdrCore",
  "-F",
  work,
  "-sdk",
  sdk,
  "-target",
  target,
  "-emit-module",
  "-emit-module-path",
  path.join(work, "module/OdrCore.swiftmodule"),
  "-emit-symbol-graph",
  "-emit-symbol-graph-dir",
  path.join(work, "swift"),
  ...globSync(path.join(apple, "swift/*.swift")),
);

// The Swift tools drop the comments of the Objective-C headers. clang has them,
// under the same symbol ids.
const clangGraph = path.join(work, "clang/OdrCoreObjC.symbols.json");
run(
  "clang",
  "-extract-api",
  "-fobjc-arc",
  "-x",
  "objective-c-header",
  "-isysroot",
  sdk,
  "-target",
  target,
  "-F",
  work,
  "--product-name=OdrCoreObjC",
  ...globSync(path.join(work, "OdrCoreObjC.framework/Headers/*.h")),
  "-o",
  clangGraph,
);
const graphs = globSync(path.join(work, "swift/*.symbols.json")).map((file) =>
  JSON.parse(readFileSync(file, "utf8")),
);
const swiftNames = new Map(
  graphs.flatMap((graph) =>
    graph.symbols.map((symbol) => [
      symbol.identifier.precise,
      symbol.pathComponents.join("."),
    ]),
  ),
);
const { symbols } = JSON.parse(readFileSync(clangGraph, "utf8"));
const renamed = new Map(
  symbols.map(({ identifier, names }) => [
    names.title,
    swiftNames.get(identifier.precise),
  ]),
);
const comments = new Map();
for (const { identifier, docComment } of symbols) {
  if (!docComment) continue;
  for (const line of docComment.lines) {
    line.text = line.text
      .replace(/\bODR\w+/g, (name) => renamed.get(name) ?? name)
      .replace("@warning", "Warning:");
  }
  comments.set(identifier.precise, docComment);
  // a property that the Swift layer declares anew, with a Swift optional
  const property = identifier.precise.match(
    /^c:objc\(cs\)ODR(\w+)\(py\)(\w+)$/,
  );
  if (property) comments.set(`${property[1]}.${property[2]}`, docComment);
}

const isOwn = ({ identifier, kind, pathComponents }) =>
  // what the compiler adds to every enum and option set
  !identifier.precise.includes("::SYNTHESIZED::") &&
  kind.identifier !== "swift.func.op" &&
  !["hash(into:)", "hashValue", "init(rawValue:)", "rawValue"].includes(
    pathComponents.at(-1),
  ) &&
  !pathComponents.some((name) => name.startsWith("__"));

/** Takes the declaration apart at its parameters. */
function signature(symbol) {
  const parts = { pre: [], params: [[]], post: [] };
  let list = parts.pre;
  let depth = 0;
  const isCall = /func|method|init/.test(symbol.kind.identifier);
  const add = (text) => {
    if (typeof list.at(-1) === "string") list.push(list.pop() + text);
    else list.push(text);
  };
  for (const {
    kind,
    spelling,
    preciseIdentifier,
  } of symbol.declarationFragments) {
    if (kind === "typeIdentifier") {
      list.push(preciseIdentifier ? [spelling, preciseIdentifier] : spelling);
      continue;
    }
    for (const c of spelling) {
      if (isCall && c === "(" && ++depth === 1 && list === parts.pre) {
        list = parts.params[0];
      } else if (
        isCall &&
        c === ")" &&
        --depth === 0 &&
        parts.params.includes(list)
      ) {
        list = parts.post;
      } else if (c === "," && depth === 1 && parts.params.includes(list)) {
        list = [];
        parts.params.push(list);
      } else if (c !== " " || list.length || !parts.params.includes(list)) {
        add(c);
      }
    }
  }
  if (!isCall) return { pre: parts.pre };
  return { ...parts, params: parts.params.filter((p) => p.length) };
}

const sections = {
  "swift.init": "Initializers",
  "swift.method": "Methods",
  "swift.type.method": "Type methods",
  "swift.property": "Properties",
  "swift.type.property": "Type properties",
  "swift.typealias": "Types",
};
const kinds = {
  "swift.typealias": "type",
  "swift.func": "function",
  "swift.var": "variable",
};

// One import brings both modules, so they are one in the reference.
const byPath = new Map();
for (const symbol of graphs.flatMap((graph) => graph.symbols).filter(isOwn)) {
  const name = symbol.pathComponents.join(".");
  const comment =
    symbol.docComment ??
    comments.get(symbol.identifier.precise) ??
    comments.get(name);
  const title = symbol.pathComponents.at(-1);
  const item = {
    id: symbol.identifier.precise,
    name: title.replace(/\(.*/, ""),
    kind:
      kinds[symbol.kind.identifier] ?? symbol.kind.identifier.split(".").at(-1),
    section: sections[symbol.kind.identifier] ?? "Types",
    signature: signature(symbol),
    doc: (comment?.lines ?? [])
      .map(({ text }) => text)
      .join("\n")
      .trim(),
    bases: [],
    values: [],
    members: [],
  };
  // the Swift layer declares some of the Objective-C names anew
  const known = byPath.get(name);
  if (!known) byPath.set(name, item);
  else if (!known.doc) known.doc = item.doc;
}
const byId = new Map([...byPath].map(([, item]) => [item.id, item]));
for (const { kind, source, target } of graphs.flatMap(
  (graph) => graph.relationships,
)) {
  if (kind === "inheritsFrom" && byId.has(source) && byId.has(target)) {
    byId.get(source).bases.push([byId.get(target).name, target]);
  }
}
// `Color` is an alias of the C struct `ODRColor`; the reference only has `Color`
for (const [name, alias] of byPath) {
  const struct = alias.kind === "type" && byPath.get(`ODR${name}`);
  if (!struct) continue;
  byPath.delete(name);
  struct.name = name;
  struct.signature.pre = struct.signature.pre.map((token) =>
    typeof token === "string" ? token.replace(`ODR${name}`, name) : token,
  );
  struct.doc ||= alias.doc;
}
const shortName = ([name, id]) =>
  name === `ODR${byId.get(id)?.name}` ? name.slice(3) : name;
const unprefixed = (list) =>
  list.map((token) =>
    typeof token === "string" ? token : [shortName(token), token[1]],
  );
for (const { signature: parts } of byPath.values()) {
  for (const key of ["pre", "post"])
    if (parts[key]) parts[key] = unprefixed(parts[key]);
  if (parts.params) parts.params = parts.params.map(unprefixed);
}

const pages = [];
const functions = [];
for (const [name, item] of byPath) {
  const parent = byPath.get(name.split(".").slice(0, -1).join("."));
  if (parent)
    (item.kind === "case" ? parent.values : parent.members).push(item);
  else if (["function", "variable", "type"].includes(item.kind)) {
    functions.push({
      ...item,
      section:
        { function: "Functions", type: "Types" }[item.kind] ?? "Constants",
    });
  } else if (!name.includes(".")) pages.push({ items: [item] });
  // what it adds to a type of the system
  else
    functions.push({
      ...item,
      name: `${name.split(".")[0]}.${item.name}`,
      section: "Extensions",
    });
}
if (functions.length)
  pages.push({ title: "OdrCore", file: "odr.hpp", items: functions });

mkdirSync(".api", { recursive: true });
writeFileSync(".api/swift.json", JSON.stringify({ pages }, null, 1));
