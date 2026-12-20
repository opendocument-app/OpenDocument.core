// Writes the Swift reference to public/swift. Needs Xcode, but no built
// framework: the symbols are read off the headers and the Swift sources.

import { spawnSync } from 'node:child_process';
import { existsSync, globSync, mkdirSync, mkdtempSync, readFileSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';

const apple = path.resolve('../../apple');
const target = 'arm64-apple-macos12';

if (process.platform !== 'darwin') {
  const found = existsSync('public/swift') ? 'using the one in public/swift' : 'leaving it out';
  console.log(`the Swift reference needs macOS, ${found}`);
  process.exit(0);
}

function run(...command) {
  const { status, error, stdout, stderr } = spawnSync('xcrun', command, { encoding: 'utf8' });
  if (error) throw error;
  if (status !== 0) {
    console.error(stdout + stderr);
    process.exit(status ?? 1);
  }
  return stdout.trim();
}

const work = mkdtempSync(path.join(tmpdir(), 'odr-swift-'));
process.on('exit', () => rmSync(work, { recursive: true, force: true }));
for (const name of ['clang', 'swift', 'graphs', 'module', 'OdrCore.docc', 'OdrCoreObjC.framework/Modules']) {
  mkdirSync(path.join(work, name), { recursive: true });
}
symlinkSync(path.join(apple, 'include/OdrCoreObjC'), path.join(work, 'OdrCoreObjC.framework/Headers'));
symlinkSync(path.join(apple, 'module.modulemap'), path.join(work, 'OdrCoreObjC.framework/Modules/module.modulemap'));

const sdk = run('--show-sdk-path');
run(
  'swift-symbolgraph-extract', '-module-name', 'OdrCoreObjC', '-F', work, '-sdk', sdk,
  '-target', target, '-minimum-access-level', 'public', '-output-dir', path.join(work, 'swift'),
);
run(
  'swiftc', '-module-name', 'OdrCore', '-F', work, '-sdk', sdk, '-target', target,
  '-emit-module', '-emit-module-path', path.join(work, 'module/OdrCore.swiftmodule'),
  '-emit-symbol-graph', '-emit-symbol-graph-dir', path.join(work, 'swift'),
  ...globSync(path.join(apple, 'swift/*.swift')),
);

// The Swift tools drop the comments of the Objective-C headers. clang has them,
// under the same symbol ids.
const clangGraph = path.join(work, 'clang/OdrCoreObjC.symbols.json');
run(
  'clang', '-extract-api', '-fobjc-arc', '-x', 'objective-c-header', '-isysroot', sdk,
  '-target', target, '-F', work, '--product-name=OdrCoreObjC',
  ...globSync(path.join(work, 'OdrCoreObjC.framework/Headers/*.h')), '-o', clangGraph,
);
const graphs = globSync(path.join(work, 'swift/*.symbols.json')).map((file) => ({
  file,
  graph: JSON.parse(readFileSync(file, 'utf8')),
}));
const swiftNames = new Map(
  graphs.flatMap(({ graph }) =>
    graph.symbols.map((symbol) => [symbol.identifier.precise, symbol.pathComponents.join('.')]),
  ),
);
const { symbols } = JSON.parse(readFileSync(clangGraph, 'utf8'));
const renamed = new Map(
  symbols.map(({ identifier, names }) => [names.title, swiftNames.get(identifier.precise)]),
);
const comments = new Map();
for (const { identifier, docComment } of symbols) {
  if (!docComment) continue;
  for (const line of docComment.lines) {
    line.text = line.text.replace(/\bODR\w+/g, (name) => renamed.get(name) ?? name);
  }
  comments.set(identifier.precise, docComment);
  // a property that the Swift layer declares anew, with a Swift optional
  const property = identifier.precise.match(/^c:objc\(cs\)ODR(\w+)\(py\)(\w+)$/);
  if (property) comments.set(`${property[1]}.${property[2]}`, docComment);
}

// One import brings both modules, so they are one in the reference.
let documented = 0;
let total = 0;
for (const { file, graph } of graphs) {
  graph.module.name = 'OdrCore';
  for (const symbol of graph.symbols) {
    symbol.docComment ??=
      comments.get(symbol.identifier.precise) ?? comments.get(symbol.pathComponents.join('.'));
    total += 1;
    documented += symbol.docComment ? 1 : 0;
  }
  const name = path.basename(file).replace(/^OdrCoreObjC/, 'OdrCore.objc').replace('@', '.');
  writeFileSync(path.join(work, 'graphs', name), JSON.stringify(graph));
}
console.log(`${documented} of ${total} symbols are documented`);

const version = process.env.ODR_DOCS_VERSION ?? '';
writeFileSync(
  path.join(work, 'OdrCore.docc/OdrCore.md'),
  `# \`\`OdrCore\`\`

OpenDocument.core ${version} for iOS and macOS.

## Overview

The [guides](https://docs.opendocument.app/guides/open/) show how to open,
render, read and edit a document. Start with \`\`DecodedFile\`\` here.
`,
);
mkdirSync('public', { recursive: true });
run(
  'docc', 'convert', path.join(work, 'OdrCore.docc'),
  '--fallback-display-name', 'OdrCore',
  '--fallback-bundle-identifier', 'app.opendocument.core',
  '--additional-symbol-graph-dir', path.join(work, 'graphs'),
  '--transform-for-static-hosting', '--hosting-base-path', 'swift',
  '--warnings-as-errors',
  '--output-path', 'public/swift',
);
// DocC leaves a "not found" page at the root
writeFileSync(
  'public/swift/index.html',
  '<!doctype html><meta http-equiv="refresh" content="0; url=/swift/documentation/odrcore/">\n',
);
