// Writes the pages whose text lives elsewhere in the repository: the binding
// READMEs, the format table, the design docs and the changelog.

import {
  copyFile,
  mkdir,
  readdir,
  readFile,
  stat,
  writeFile,
} from "node:fs/promises";
import path from "node:path";
import { fileURLToPath } from "node:url";

const site = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const root = path.resolve(site, "../..");
const content = path.join(site, "src/content/docs");

const repository = "https://github.com/opendocument-app/OpenDocument.core";
const ref = process.env.ODR_DOCS_REF || "main";

/** Each page: its source, its slug, and the title where the `#` heading does
 * not serve. `section` takes one `##` section instead of the whole file. */
const pages = [
  {
    source: "README.md",
    section: "Formats",
    slug: "formats",
    title: "Supported formats",
  },
  { source: "python/README.md", slug: "bindings/python", title: "Python" },
  { source: "jni/README.md", slug: "bindings/java", title: "Java" },
  { source: "android/README.md", slug: "bindings/android", title: "Android" },
  { source: "apple/README.md", slug: "bindings/swift", title: "Swift" },
  {
    source: "wasm/README.md",
    slug: "bindings/javascript",
    title: "JavaScript",
  },
  { source: "CHANGELOG.md", slug: "changelog" },
];

const design = "docs/design";
for (const name of (await readdir(path.join(root, design))).sort()) {
  if (name === "README.md") {
    pages.push({
      source: `${design}/${name}`,
      slug: "internals",
      title: "Design docs",
      order: 0,
    });
  } else if (name.endsWith(".md")) {
    pages.push({
      source: `${design}/${name}`,
      slug: `internals/${name.slice(0, -3)}`,
    });
  } else {
    await mkdir(path.join(site, "public/internals"), { recursive: true });
    await copyFile(
      path.join(root, design, name),
      path.join(site, "public/internals", name),
    );
  }
}

const slugs = new Map(
  pages.filter((p) => !p.section).map((p) => [p.source, p.slug]),
);

/** Where a relative link of `source` leads on the site, or on GitHub. */
async function resolveLink(source, target) {
  if (/^([a-z][a-z0-9+.-]*:|#|\/)/i.test(target)) return target;
  const [file, anchor] = target.split("#");
  const linked = path.posix.normalize(
    path.posix.join(path.posix.dirname(source), file),
  );
  const info = await stat(path.join(root, linked)).catch(() => {
    throw new Error(`${source} links ${target}, which does not exist`);
  });
  const hash = anchor ? `#${anchor}` : "";
  if (slugs.has(linked)) return `/${slugs.get(linked)}/${hash}`;
  if (linked.startsWith(`${design}/`) && linked.endsWith(".html")) {
    return `/internals/${path.posix.basename(linked)}`;
  }
  return `${repository}/${info.isDirectory() ? "tree" : "blob"}/${ref}/${linked}${hash}`;
}

/** A row of the formats table: the family kept on one line, and Read and Edit
 * marked as yes, no or something between. */
function formatRow(line) {
  const cells = line.split("|");
  if (
    cells.length < 6 ||
    /^[\s:-]*$/.test(cells[2]) ||
    cells[1].trim() === "Format"
  )
    return line;
  cells[1] = ` <span class="odr-format">${cells[1].trim()}</span> `;
  for (const i of [2, 3]) {
    const value = cells[i].trim();
    const kind =
      value === "yes" ? "odr-yes" : value === "no" ? "odr-no" : "odr-partial";
    cells[i] = ` <span class="${kind}">${value}</span> `;
  }
  return cells.join("|");
}

function takeSection(source, text, section) {
  const parts = text.split(/^(?=## )/m);
  const found = parts.find((part) => part.startsWith(`## ${section}\n`));
  if (!found) throw new Error(`${source} has no section ${section}`);
  return found.replace(/^## .*\n/, "");
}

for (const { source, section, slug, title, order } of pages) {
  let text = await readFile(path.join(root, source), "utf8");
  const heading = text.match(/^# (.+)\n/);
  text = section
    ? takeSection(source, text, section)
    : text.replace(/^# .+\n/, "");

  if (slug === "formats") {
    text = text.split("\n").map(formatRow).join("\n");
  }

  let fenced = false;
  const lines = [];
  for (const line of text.trim().split("\n")) {
    if (/^\s*(```|~~~)/.test(line)) fenced = !fenced;
    let out = line;
    if (!fenced) {
      for (const [whole, target] of line.matchAll(/\]\(([^)\s]+)\)/g)) {
        const resolved = await resolveLink(source, target);
        out = out.replace(whole, () => `](${resolved})`);
      }
    }
    lines.push(out);
  }

  const frontmatter = [
    "---",
    `title: ${JSON.stringify(title ?? heading[1].replaceAll("`", ""))}`,
    `editUrl: ${repository}/edit/main/${source}`,
    ...(order === undefined ? [] : ["sidebar:", `  order: ${order}`]),
    "---",
  ];
  const file = path.join(
    content,
    slug === "internals" ? "internals/index.md" : `${slug}.md`,
  );
  await mkdir(path.dirname(file), { recursive: true });
  await writeFile(file, `${frontmatter.join("\n")}\n\n${lines.join("\n")}\n`);
}
console.log(`synced ${pages.length} pages`);
