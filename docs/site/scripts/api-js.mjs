// Writes the JavaScript APIs, as TypeDoc reads their declarations: the npm
// package to .api/js.json, and what a rendered page offers to .api/page.json.

import { spawnSync } from "node:child_process";
import {
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";

import { ReflectionKind as Kind } from "typedoc";

const work = mkdtempSync(path.join(tmpdir(), "odr-js-"));
process.on("exit", () => rmSync(work, { recursive: true, force: true }));
function read(options) {
  const json = path.join(work, "api.json");
  const { status, error } = spawnSync(
    "npx",
    ["typedoc", "--options", options, "--json", json],
    { stdio: "inherit" },
  );
  if (error) throw error;
  if (status !== 0) process.exit(status ?? 1);
  return JSON.parse(readFileSync(json, "utf8"));
}

// a link can name the signature of a function instead of the function, or the
// copy of a member that another type inherits
let owners;
const ownersOf = (api) =>
  new Map(
    api.children.flatMap(({ children = [] }) =>
      children.flatMap(({ id, inheritedFrom, signatures = [] }) => {
        const owner = inheritedFrom?.target;
        const own = typeof owner === "number" ? owner : id;
        return [id, ...signatures.map((s) => s.id)].map((from) => [from, own]);
      }),
    ),
  );

const between = (lists, separator) =>
  lists.flatMap((list, i) => (i ? [separator, ...list] : list));

function type(node) {
  switch (node?.type) {
    case undefined:
      return ["any"];
    case "intrinsic":
    case "unknown":
      return [node.name];
    case "literal":
      return [
        typeof node.value === "string" ? `'${node.value}'` : String(node.value),
      ];
    case "reference": {
      const name =
        typeof node.target === "number"
          ? [node.name, String(node.target)]
          : node.name;
      return node.typeArguments
        ? [name, "<", ...between(node.typeArguments.map(type), ", "), ">"]
        : [name];
    }
    case "array": {
      const simple = !["union", "reflection", "intersection"].includes(
        node.elementType.type,
      );
      return simple
        ? [...type(node.elementType), "[]"]
        : ["(", ...type(node.elementType), ")[]"];
    }
    case "union":
      return between(
        node.types.map((t) =>
          t.type === "reflection" && t.declaration.signatures
            ? ["(", ...type(t), ")"]
            : type(t),
        ),
        " | ",
      );
    case "intersection":
      return between(
        node.types.map((t) =>
          t.type === "union" ? ["(", ...type(t), ")"] : type(t),
        ),
        " & ",
      );
    case "tuple":
      return ["[", ...between((node.elements ?? []).map(type), ", "), "]"];
    case "namedTupleMember":
      return [`${node.name}: `, ...type(node.element)];
    case "typeOperator":
      return [`${node.operator} `, ...type(node.target)];
    case "indexedAccess":
      return [...type(node.objectType), "[", ...type(node.indexType), "]"];
    case "query":
      return ["typeof ", ...type(node.queryType)];
    case "templateLiteral":
      return [
        `\`${node.head}`,
        ...node.tail.flatMap(([part, text]) => [
          "${",
          ...type(part),
          `}${text}`,
        ]),
        "`",
      ];
    case "reflection": {
      const [signature] = node.declaration.signatures ?? [];
      if (signature)
        return [
          "(",
          ...between(parameters(signature), ", "),
          ") => ",
          ...type(signature.type),
        ];
      return [
        "{ ",
        ...between((node.declaration.children ?? []).map(field), "; "),
        " }",
      ];
    }
    default:
      throw new Error(`no text for the type ${node.type}`);
  }
}

const field = ({ name, flags, type: t }) => [
  `${name}${flags.isOptional ? "?" : ""}: `,
  ...type(t),
];
const parameters = ({ parameters: list = [] }) =>
  list.map((p) => [
    ...(p.flags.isRest ? ["..."] : []),
    ...field(p),
    ...(p.defaultValue ? [` = ${p.defaultValue}`] : []),
  ]);

function text(parts = []) {
  return parts
    .map((part) => {
      if (part.kind !== "inline-tag") return part.text;
      return typeof part.target === "number"
        ? `[\`${part.text}\`](ref:${owners.get(part.target) ?? part.target})`
        : `\`${part.text}\``;
    })
    .join("");
}

function doc(comment) {
  if (!comment) return "";
  const tags = (comment.blockTags ?? []).map(
    ({ tag, name, content }) =>
      `- ${{ "@returns": "Returns", "@throws": "Throws" }[tag] ?? `\`${name}\`:`} ${text(content).trim()}`,
  );
  return [text(comment.summary).trim(), tags.join("\n")]
    .filter(Boolean)
    .join("\n\n");
}

function member(node) {
  const prefix = [
    node.flags.isStatic && "static ",
    node.flags.isReadonly && "readonly ",
  ].filter(Boolean);
  const base = {
    id: String(node.id),
    name: node.name.replace(/^\[(.*)\]$/, "Symbol.$1"),
  };
  if (node.signatures) {
    const constructor = node.kind === Kind.Constructor;
    return node.signatures.map((signature) => ({
      ...base,
      kind: "function",
      section: constructor
        ? "Constructors"
        : node.flags.isStatic
          ? "Static methods"
          : "Methods",
      signature: {
        pre: [
          ...prefix,
          node.name.replace(/^\[(.*)\]$/, "[Symbol.$1]") +
            (node.flags.isOptional ? "?" : ""),
        ],
        params: parameters(signature),
        post: constructor ? [] : [": ", ...type(signature.type)],
      },
      doc: doc(signature.comment),
    }));
  }
  const read = node.getSignature ?? node;
  return [
    {
      ...base,
      kind: "property",
      section: "Properties",
      signature: { pre: [...prefix, ...field({ ...node, type: read.type })] },
      doc: doc(read.comment ?? node.comment),
    },
  ];
}

// the constructor TypeScript assumes where none is declared
const isCalled = ({ section, signature: { params }, doc: text }) =>
  section !== "Constructors" || params.length || text;

const hasPage = ({ target }) => typeof target === "number";

// a namespace is what the page declares of `window`
const pagesOf = (api) =>
  api.children
    .filter(({ kind }) => ![Kind.Reference, Kind.Namespace].includes(kind))
    .map((node) => {
      const kind = {
        [Kind.Class]: "class",
        [Kind.Interface]: "interface",
        [Kind.TypeAlias]: "type",
      }[node.kind];
      if (!kind) throw new Error(`no page for ${node.name}`);
      return {
        items: [
          {
            id: String(node.id),
            name: node.name,
            kind,
            signature: {
              pre:
                kind === "type"
                  ? [`type ${node.name} = `, ...type(node.type)]
                  : [`${kind} ${node.name}`],
            },
            doc: doc(node.comment),
            bases: (node.extendedTypes ?? []).map((base) =>
              hasPage(base)
                ? [base.name, String(base.target)]
                : [
                    type(base)
                      .map((t) => (Array.isArray(t) ? t[0] : t))
                      .join(""),
                  ],
            ),
            // what it inherits is on the page of its base, if that has one
            members: (node.children ?? [])
              .filter(
                (child) =>
                  !child.inheritedFrom || !node.extendedTypes.every(hasPage),
              )
              .flatMap(member)
              .filter(isCalled),
          },
        ],
      };
    });

mkdirSync(".api", { recursive: true });
for (const [id, options] of [
  ["js", "typedoc.json"],
  ["page", "typedoc.page.json"],
]) {
  const api = read(options);
  owners = ownersOf(api);
  writeFileSync(
    `.api/${id}.json`,
    JSON.stringify({ pages: pagesOf(api) }, null, 1),
  );
}
