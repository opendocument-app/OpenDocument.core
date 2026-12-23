// The API references. A script per language writes what it reads to .api, and
// scripts/api-pages.mjs makes the pages of all of them.

import { existsSync, readFileSync } from "node:fs";

export const languages = [
  { id: "cpp", label: "C++", highlight: "cpp", guide: "/cpp-setup/" },
  {
    id: "python",
    label: "Python",
    highlight: "python",
    guide: "/bindings/python/",
  },
  {
    id: "java",
    label: "Java and Android",
    highlight: "java",
    guide: "/bindings/java/",
  },
  {
    id: "swift",
    label: "Swift",
    highlight: "swift",
    guide: "/bindings/swift/",
  },
  {
    id: "js",
    label: "JavaScript",
    highlight: "typescript",
    guide: "/bindings/javascript/",
  },
  {
    id: "page",
    label: "Rendered page",
    highlight: "typescript",
    guide: "/guides/browser-editing/",
  },
];

/** The label of a sidebar group that holds the pages of one language. The
 * middleware tells them from the rest by it. */
export const groupLabel = ({ id }) => `api:${id}`;

const read = (name, missing) => {
  const file = new URL(`../.api/${name}.json`, import.meta.url);
  return existsSync(file) ? JSON.parse(readFileSync(file, "utf8")) : missing;
};

/** One sidebar group per language, as scripts/api-pages.mjs left them. */
export const referenceSidebar = () => read("sidebar", []);

/** Links the C++ names in the text of the guides to their reference. */
export function linkNames() {
  const names = read("names", {});
  const visit = (node) => {
    node.children = node.children.map((child) => {
      if (child.type === "inlineCode") {
        const name = child.value.replace(/\(.*\)$/, "");
        const url = Object.hasOwn(names, name) && names[name];
        return url ? { type: "link", url, children: [child] } : child;
      }
      if (child.children && !["link", "heading"].includes(child.type))
        visit(child);
      return child;
    });
  };
  return (tree, file) => {
    if (/docs\/(guides\/|architecture|cpp-setup)/.test(file.path)) visit(tree);
  };
}
