// Writes the pages of the API references from what the scripts of the languages
// left in .api:
//
//   { pages: [{ title?, file?, items: [item] }] }
//   item: { id, name, kind, section?, signature, doc, bases?, values?, members?,
//     notes? }, the last being what a section of the members starts with
//   signature: { pre, params?, post? }, each a list of tokens
//   token: a text, or [text, id of what it names]
//
// `doc` is markdown, with `ref:<id>` as the target of a link to an item.

import {
  existsSync,
  mkdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import path from "node:path";

import GithubSlugger, { slug } from "github-slugger";
import { codeToHtml } from "shiki";

import { groupLabel, languages } from "../src/references.mjs";
import { groupOf, groupsOf } from "./api-groups.mjs";

const content = "src/content/docs";
const width = 80;
const version = process.env.ODR_DOCS_VERSION ?? "";

const escapeHtml = (text) =>
  text.replace(
    /[&<>"]/g,
    (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c],
  );
/** Apart from the headings, which can have the name of a value. */
const valueAnchor = ({ name }) => `value-${name}`;
const textOf = (tokens = []) =>
  tokens.map((t) => (typeof t === "string" ? t : t[0])).join("");

/** What a page is called: its title, or the name of the one thing on it. */
const titleOf = (page) => page.title ?? page.items[0].name;
const slugOf = (page) =>
  slug(
    titleOf(page)
      .replace(/^odr\//, "")
      .replace(/::|[./]/g, "-"),
  );

/** The items under the heading of their section, in order. Those of a type that
 * is not alone on its page get no headings. */
function sectionsOf(items, nested = false) {
  if (nested) return [["", items]];
  const sections = new Map();
  for (const item of items) {
    const name = item.section ?? "";
    sections.set(name, [...(sections.get(name) ?? []), item]);
  }
  return [...sections];
}

/** Overloads share a heading. */
function overloadsOf(items) {
  const byName = new Map();
  for (const item of items)
    byName.set(item.name, [...(byName.get(item.name) ?? []), item]);
  return [...byName.values()];
}

/** Gives every item the address of its heading, as Starlight will write it. */
function address(page, url, urls) {
  const slugger = new GithubSlugger();
  const visit = (items, nested) => {
    for (const [section, members] of sectionsOf(items, nested)) {
      if (section) slugger.slug(section);
      for (const overloads of overloadsOf(members)) {
        const anchor = slugger.slug(overloads[0].name);
        for (const item of overloads) urls.set(item.id, `${url}#${anchor}`);
        for (const item of overloads) inside(item, true);
      }
    }
  };
  const inside = (item, nested) => {
    for (const value of item.values ?? [])
      urls.set(value.id, `${url}#${valueAnchor(value)}`);
    visit(item.members ?? [], nested);
  };
  if (page.title) {
    visit(page.items);
  } else {
    urls.set(page.items[0].id, url);
    inside(page.items[0]);
  }
}

function layOut({ pre, params, post = [] }) {
  if (!params) return [...pre, ...post];
  const flat = [
    ...pre,
    "(",
    ...params.flatMap((p, i) => (i ? [", ", ...p] : p)),
    ")",
    ...post,
  ];
  if (params.length === 0 || textOf(flat).length <= width) return flat;
  return [
    ...pre,
    "(\n",
    ...params.flatMap((p, i) => [
      "    ",
      ...p,
      i < params.length - 1 ? ",\n" : "\n",
    ]),
    ")",
    ...post,
  ];
}

async function code(signature, language, urls) {
  let text = "";
  const decorations = [];
  for (const token of layOut(signature)) {
    const [part, id] = typeof token === "string" ? [token] : token;
    if (id && urls.has(id)) {
      decorations.push({
        start: text.length,
        end: text.length + part.length,
        alwaysWrap: true,
        tagName: "a",
        properties: { href: urls.get(id) },
      });
    }
    text += part;
  }
  const html = await codeToHtml(text, {
    lang: language.highlight,
    themes: { light: "github-light-default", dark: "github-dark-default" },
    defaultColor: false,
    decorations,
  });
  return html.replace(
    /^<pre class="[^"]*" style="[^"]*" tabindex="0">/,
    '<pre class="odr-signature">',
  );
}

class Writer {
  constructor(language, urls) {
    this.language = language;
    this.urls = urls;
    this.missing = new Set();
    this.names = new Map();
    const add = (items, prefix) => {
      for (const item of items) {
        const name = prefix + item.name;
        if (!this.names.has(name) && (prefix || item.members || item.values)) {
          this.names.set(name, urls.get(item.id));
        }
        add([...(item.members ?? []), ...(item.values ?? [])], `${name}.`);
      }
    };
    add(
      language.pages.flatMap((page) => page.items),
      "",
    );
  }

  doc(text) {
    const linked = (text ?? "").replace(
      /\[((?:\\.|[^\]])*)\]\(ref:([^)]+)\)/g,
      (_, label, id) => {
        if (this.urls.has(id)) return `[${label}](${this.urls.get(id)})`;
        this.missing.add(id);
        return label;
      },
    );
    // a name in backticks links itself, outside of links and code blocks
    return linked.replace(
      /```[^]*?```|\[(?:\\.|[^\]])*\]\([^)]*\)|`([A-Za-z_][\w.]*)(?:\(\))?`/g,
      (whole, name) => {
        const url = this.names.get(name);
        return url && url !== this.page ? `[${whole}](${url})` : whole;
      },
    );
  }

  async items(items, level, nested, notes = {}) {
    const out = [];
    for (const [section, members] of sectionsOf(items, nested)) {
      if (section)
        out.push(`${"#".repeat(level)} ${section}`, this.doc(notes[section]));
      for (const overloads of overloadsOf(members))
        out.push(await this.member(overloads, level + (section ? 1 : 0)));
    }
    return out.join("\n\n");
  }

  async member(overloads, level) {
    const [first] = overloads;
    // the signature of a field says all that its heading would
    const compact = !first.signature.params && !first.members && !first.values;
    const out = [
      `<div class="odr-member${compact ? " odr-field" : ""}">`,
      `${"#".repeat(Math.min(level, 6))} \`${first.name}\``,
    ];
    for (const item of overloads)
      out.push(await this.body(item, level + 1, true));
    out.push("</div>");
    return out.join("\n\n");
  }

  async body(item, level, nested) {
    const out = [await code(item.signature, this.language, this.urls)];
    if (item.doc) out.push(this.doc(item.doc));
    if (item.bases?.length || item.derived?.length)
      out.push(this.relations(item));
    if (item.values?.length) out.push(this.values(item.values));
    if (item.members?.length)
      out.push(await this.items(item.members, level, nested, item.notes));
    return out.join("\n\n");
  }

  link([text, id]) {
    const label = `<code>${escapeHtml(text)}</code>`;
    return this.urls.has(id)
      ? `<a href="${this.urls.get(id)}">${label}</a>`
      : label;
  }

  relations({ bases = [], derived = [] }) {
    const row = (label, tokens) =>
      tokens.length
        ? `<div><dt>${label}</dt><dd>${tokens.map((t) => this.link(t)).join(" ")}</dd></div>`
        : "";
    return `<dl class="odr-relations">${row("Extends", bases)}${row("Extended by", derived)}</dl>`;
  }

  values(values) {
    const rows = values.map(
      ({ name, doc }) =>
        `<dt id="${valueAnchor({ name })}"><code>${name}</code></dt>\n<dd>\n\n${this.doc(doc)}\n\n</dd>`,
    );
    const bare = values.every(({ doc }) => !doc) ? " odr-bare" : "";
    return `<dl class="odr-values${bare}">\n${rows.join("\n")}\n</dl>`;
  }
}

/** The first sentence of a comment, as plain text. */
function summaryOf(page) {
  if (page.title) {
    const sections = sectionsOf(page.items).map(([name]) => name.toLowerCase());
    return sections.join(", ").replace(/^./, (c) => c.toUpperCase());
  }
  const first = (page.items[0].doc ?? "").split(/\n\n/)[0].replace(/\s+/g, " ");
  const plain = first
    .replace(/\[((?:\\.|[^\]])*)\]\([^)]+\)/g, "$1")
    .replaceAll("`", "")
    .replace(/\\(.)/g, "$1");
  return plain.match(/^.*?[.;:](?=\s|$)/)?.[0].replace(/[;:]$/, ".") ?? plain;
}

const frontmatter = (fields) =>
  `---\n${Object.entries(fields)
    .map(([key, value]) => `${key}: ${JSON.stringify(value)}`)
    .join("\n")}\n---\n`;

const models = languages
  .filter(({ id }) => existsSync(`.api/${id}.json`))
  .map((language) => ({
    ...language,
    ...JSON.parse(readFileSync(`.api/${language.id}.json`, "utf8")),
  }));

const sharedName = (page) => titleOf(page).replace(/(Error|Exception)$/, "");
for (const model of models) {
  model.urls = new Map();
  const seen = new Map();
  for (const page of model.pages) {
    const name = slugOf(page);
    if (seen.has(name))
      throw new Error(
        `${model.id}: ${titleOf(page)} and ${seen.get(name)} share a page`,
      );
    seen.set(name, titleOf(page));
    page.url = `/${model.id}/${name}/`;
    address(page, page.url, model.urls);
  }
  const items = new Map(
    model.pages.flatMap((page) => page.items).map((item) => [item.id, item]),
  );
  for (const item of items.values()) {
    for (const [, id] of item.bases ?? []) {
      if (items.has(id))
        (items.get(id).derived ??= []).push([item.name, item.id]);
    }
  }
}

const files = new Map();
for (const page of models.find(({ id }) => id === "cpp")?.pages ?? []) {
  for (const item of page.items)
    files.set(item.name.replace(/(Error|Exception)$/, ""), page.file);
}

const sidebar = [];
for (const model of models) {
  const directory = path.join(content, model.id);
  rmSync(directory, { recursive: true, force: true });
  mkdirSync(directory, { recursive: true });
  const writer = new Writer(model, model.urls);
  const grouped = new Map(groupsOf(model.id).map((group) => [group, []]));

  for (const page of model.pages) {
    const title = titleOf(page);
    const [only] = page.items;
    const group = groupOf(
      model.id,
      page.file ?? files.get(sharedName(page)),
      title,
    );
    if (!group)
      throw new Error(`${model.id}: api-groups.mjs has no group for ${title}`);
    grouped.get(group).push(page);

    writer.page = page.url;
    const others = page.title
      ? []
      : models
          .filter((other) => other !== model)
          .map((other) => [
            other,
            other.pages.find(
              (p) => !p.title && sharedName(p) === sharedName(page),
            ),
          ])
          .filter(([, twin]) => twin);
    const facts = [
      page.title
        ? `<span class="odr-kind">${{ cpp: "header", python: "module" }[model.id] ?? "functions"}</span>`
        : `<span class="odr-kind odr-kind-${only.kind}">${only.kind}</span>`,
      model.id === "cpp"
        ? `<code>#include &lt;odr/${page.file}&gt;</code>`
        : "",
      ...(others.length
        ? [
            `<span class="odr-twins">Also in ${others.map(([o, p]) => `<a href="${p.url}">${o.label}</a>`).join("")}</span>`,
          ]
        : []),
    ].join("");
    const body = page.title
      ? await writer.items(page.items, 2)
      : await writer.body(only, 2);
    writeFileSync(
      path.join(directory, `${slugOf(page)}.md`),
      [
        frontmatter({
          title,
          description:
            summaryOf(page) ||
            `${title} in the ${model.label} API of OpenDocument.core.`,
          editUrl: false,
        }),
        // a search finds the same name in every language
        `<div class="odr-facts not-content" data-pagefind-ignore data-pagefind-meta="title:${escapeHtml(title)} · ${model.label}">${facts}</div>`,
        body,
        "",
      ].join("\n\n"),
    );
  }
  if (writer.missing.size)
    throw new Error(
      `${model.id}: no page for ${[...writer.missing].join(", ")}`,
    );

  const used = [...grouped].filter(([, pages]) => pages.length);
  for (const [, pages] of used) {
    pages.sort(
      (a, b) =>
        Boolean(b.title) - Boolean(a.title) ||
        titleOf(a).localeCompare(titleOf(b)),
    );
  }
  writeFileSync(
    path.join(directory, "index.md"),
    [
      frontmatter({
        title: `${model.label} API`,
        description: `Every public name of the ${model.label} API of OpenDocument.core.`,
        editUrl: false,
      }),
      `${version && `This is version \`${version}\`. `}New here? Start with the [setup](${model.guide}) and the [guides](/guides/install/).`,
      ...used.flatMap(([group, pages]) => [
        `## ${group}`,
        `<ul class="odr-index not-content">\n${pages
          .map(
            (page) =>
              `<li><a href="${page.url}"><code>${escapeHtml(titleOf(page))}</code></a><span>${escapeHtml(summaryOf(page))}</span></li>`,
          )
          .join("\n")}\n</ul>`,
      ]),
      "",
    ].join("\n\n"),
  );
  sidebar.push({
    label: groupLabel(model),
    items: used.map(([group, pages]) => ({
      label: group,
      collapsed: true,
      items: pages.map((page) => ({ label: titleOf(page), link: page.url })),
    })),
  });
  console.log(`${model.label}: ${model.pages.length} pages`);
}
writeFileSync(".api/sidebar.json", JSON.stringify(sidebar));

// the names the guides can link: types as they are, functions unless the name is
// a word of its own
const names = {};
for (const page of models.find(({ id }) => id === "cpp")?.pages ?? []) {
  for (const { id, name } of page.items) {
    const url = models.find((model) => model.id === "cpp").urls.get(id);
    names[`odr::${name}`] ??= url;
    if (/^[A-Z]|_/.test(name)) names[name] ??= url;
  }
  if (page.title) names[page.title] = page.url;
}
writeFileSync(".api/names.json", JSON.stringify(names));

// Swift is only read on a Mac. Elsewhere its links lead to a note.
for (const { id, label } of languages.filter(
  ({ id }) => !models.some((model) => model.id === id),
)) {
  mkdirSync(path.join(content, id), { recursive: true });
  writeFileSync(
    path.join(content, id, "index.md"),
    `${frontmatter({ title: `${label} API`, editUrl: false })}\nThis build left the reference out.\n`,
  );
}
