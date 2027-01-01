import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";

const folder = new URL("../src/document-editor/", import.meta.url);

/// The files of the document editor from the bottom up, a line a layer: each
/// uses only what stands before it. `docs/design/document-editing.md` says what
/// each holds.
const layers = `
values: values coalesce numbering frame-geometry image-size
model: model caret step-selection empty-frames
steps: steps run-steps styles lists removed paragraphs tables list-changes
log: session/inverse session/sending history
text: edits deleting marks composition list-gestures format
objects: object-gestures table-gestures frames comments pictures slides strokes
input: clipboard-html pasting reverted-edit input keys
session: session/restore session/presence session/remote
editor: document-editor index
`;

const order = layers
  .trim()
  .split("\n")
  .flatMap((line) => line.replace(/^\w+: /, "").split(" "));

const sources = new Map(
  (readdirSync(folder, { recursive: true }) as string[])
    .filter((name) => name.endsWith(".ts"))
    .map((name) => [
      name.slice(0, -".ts".length),
      readFileSync(new URL(name, folder), "utf8"),
    ]),
);

/// What @p file imports of the editor. All name the type of the editor on top,
/// through which they reach the other parts: `owner` links tell which.
function importsOf(file: string) {
  return Array.from(
    sources
      .get(file)!
      .replace(/import type \{ DocumentEditor \} .*/g, "")
      .matchAll(/from "(\.[^"]+)\.ts"/g),
    (match) => new URL(match[1], new URL(file, folder)).href,
  )
    .filter((href) => href.startsWith(folder.href))
    .map((href) => href.slice(folder.href.length));
}

/// The file of each part, by its name on the editor.
const parts = new Map(
  Array.from(
    sources.get("document-editor")!.matchAll(/readonly (\w+) = new (\w+)\(/g),
    ([, part, type]) => [
      part,
      importsOf("document-editor").find((file) =>
        sources.get(file)!.includes(`export class ${type} `),
      )!,
    ],
  ),
);

test("every file of the document editor is in one layer", () => {
  assert.deepEqual(
    order.slice().sort(),
    Array.from(sources.keys()).sort(),
    "state a new file in `layers`, after all it uses",
  );
});

test("no import and no owner link of the document editor points up", () => {
  const up: string[] = [];
  sources.forEach((source, file) => {
    const owned = Array.from(
      source.matchAll(/this\.owner\s*\.(\w+)/g),
      ([, part]) => parts.get(part) ?? `owner.${part}`,
    );
    const before = order.slice(0, order.indexOf(file));
    new Set(importsOf(file).concat(owned)).forEach((to) => {
      if (!before.includes(to)) {
        up.push(`${file} -> ${to}`);
      }
    });
  });
  assert.deepEqual(
    up,
    [],
    `move what is used down in \`layers\`, or hand it over: ${up.join(", ")}`,
  );
});
