// The HTML of a clipboard, read as paragraphs and tables.

import { hexOf } from "../colors.ts";
import { firstFamily } from "../fonts/font-family.ts";
import type { Alignment } from "../../page-api";
import { imageSize } from "./image-size.ts";
import type { ListCount, ParagraphList } from "./lists.ts";
import { isOrdered } from "./numbering.ts";
import { IMAGE_DATA_LIMIT, IMAGE_TYPES } from "./pictures.ts";
import type { Picture } from "./pictures.ts";
import type { TextStyle } from "./styles.ts";
import { centimetres, hexOver, luminance, storable } from "./values.ts";

export type PastedInline =
  | { kind: "text"; text: string; style: TextStyle }
  | { kind: "break" }
  | { kind: "picture"; picture: Picture };

export interface PastedParagraph {
  kind: "paragraph";
  inlines: PastedInline[];
  /// Undefined where the source states none.
  align?: Alignment;
  list: ParagraphList | null;
}

export interface PastedTable {
  kind: "table";
  /// By row and column; what a merged cell covers holds nothing.
  cells: PastedParagraph[][][];
}

export type PastedBlock = PastedParagraph | PastedTable;

const DROPPED =
  "audio,base,canvas,embed,head,iframe,input,link,math,meta,noscript,object," +
  "option,script,select,style,svg,template,textarea,title,video,xml," +
  ".odr-list-marker,.odr-heading-marker,.Apple-interchange-newline";

const KEPT =
  "address,article,aside,b,big,blockquote,br,caption,center,code,dd,del,div," +
  "dl,dt,em,figcaption,figure,font,footer,h1,h2,h3,h4,h5,h6,header,hr,i,ins," +
  "kbd,li,main,mark,nav,ol,p,pre,s,samp,section,small,span,strike,strong,sub," +
  "sup,table,tbody,td,tfoot,th,thead,tr,tt,u,ul,x-p,x-s";

const ATTRIBUTES = [
  "align",
  "aria-level",
  "class",
  "color",
  "data-aria-level",
  "dir",
  "face",
  "size",
  "type",
];

// none of these loads anything
const PROPERTIES = [
  "background-color",
  "color",
  "direction",
  "display",
  "font-family",
  "font-size",
  "font-style",
  "font-weight",
  "height",
  "list-style-type",
  "text-align",
  "text-decoration",
  "text-decoration-line",
  "vertical-align",
  "white-space",
  "white-space-collapse",
  "width",
];

// what text shows whose source states nothing; no source states these
const UNSTATED = { color: "#010203", size: 15.99, font: "odr-unstated" };

const BASE_STYLE = `
:host { all: initial; position: fixed; left: 0; top: 0; width: 800px;
  height: 0; overflow: hidden; visibility: hidden; color: ${UNSTATED.color};
  font: ${UNSTATED.size}px ${UNSTATED.font}; }
table { color: inherit; font: inherit; text-align: inherit;
  white-space: inherit; }
code, kbd, pre, samp, tt { font-family: "Courier New"; font-size: inherit; }
x-p { display: block; }`;

// names for whatever the system has
const GENERIC =
  /^(serif|sans-serif|monospace|cursive|fantasy|math|emoji|system-ui|ui-.*|-apple-system|BlinkMacSystemFont|odr-unstated)$/i;

// levels count from 0
const MAX_LEVEL = 8;

// as `insertTable` takes them
const MAX_ROWS = 1000;
const MAX_COLUMNS = 63;

/// @p css without what could load a file. Nothing is only cut out, as what is
/// left could then spell it again.
function withoutLoads(css: string) {
  return css
    .replace(/\\/g, " ")
    .replace(/@import/gi, "@none")
    .replace(/(url|src|image|image-set|cross-fade)\s*\(/gi, "none(");
}

/// What Word states of a list item, in a property no browser keeps.
function wordItem(style: string, element: Element) {
  const level = /mso-list:[^;]*\blevel(\d+)/i.exec(style);
  if (level === null) {
    return null;
  }
  const marker = Array.from(element.querySelectorAll("[style]")).find((each) =>
    /mso-list:\s*ignore/i.test(each.getAttribute("style")!),
  );
  const ordered =
    marker !== undefined && /^\s*\(?[0-9a-z]+[.)]/i.test(marker.textContent);
  return `${ordered ? "ordered" : "unordered"} ${Number(level[1]) - 1}`;
}

/// What a page of ours states of the list item @p element.
function ownItem(element: Element) {
  let count: ListCount | null;
  try {
    count = JSON.parse(element.getAttribute("data-odr-count")!) as ListCount;
  } catch {
    return null;
  }
  if (count === null) {
    return null;
  }
  let level = -1;
  for (let at = element.parentElement; at !== null; at = at.parentElement) {
    level += at.classList.contains("odr-list") ? 1 : 0;
  }
  const type = isOrdered(count.format) ? "ordered" : "unordered";
  return `${type} ${Math.max(level, 0)}`;
}

interface Item {
  list: ParagraphList | null;
  /// Its first paragraph, which the others join.
  paragraph: PastedParagraph | null;
}

/// What the elements around a text make of it and its own style does not tell.
interface Around {
  underline: boolean;
  strikethrough: boolean;
  position: "normal" | "super" | "sub";
  /// The size of the line a raised or lowered text is on, whose own is smaller
  /// for being that.
  size: string | null;
  highlight: string | null;
  /// What shows behind it, null for the page.
  fill: string | null;
  link: boolean;
  item: Item | null;
}

const NOTHING_AROUND: Around = {
  underline: false,
  strikethrough: false,
  position: "normal",
  size: null,
  highlight: null,
  fill: null,
  link: false,
  item: null,
};

/// White text on a fill at most this light reads better than black.
const DARK = 0.18;

const PAGE = "#ffffff";

/// What shows behind the text of @p element, null for the page.
function fillOf(element: Element): string | null {
  const parent = element.parentElement;
  const under = parent === null ? null : fillOf(parent);
  const own = getComputedStyle(element).backgroundColor;
  return hexOver(own, under ?? PAGE) ?? under;
}

/// Whether text of @p color needs @p fill behind it. A paragraph takes none,
/// and light text cannot be read without.
function needsFill(color: string, fill: string) {
  const text = luminance(color);
  const behind = luminance(fill);
  // or the contrast, as WCAG counts it, is higher there than on the page
  return (
    behind < text &&
    (behind < DARK || (text + 0.05) ** 2 > 1.05 * (behind + 0.05))
  );
}

function sameStyle(a: TextStyle, b: TextStyle) {
  return JSON.stringify(a) === JSON.stringify(b);
}

/// @p table as paragraphs, one per row with a tab between the cells.
function flattened(table: PastedTable) {
  return table.cells.map((row): PastedParagraph => {
    const inlines: PastedInline[] = [];
    row.forEach((cell, column) => {
      if (column > 0) {
        inlines.push({ kind: "text", text: "\t", style: {} });
      }
      cell.forEach((paragraph, index) => {
        if (index > 0) {
          inlines.push({ kind: "break" });
        }
        inlines.push(...paragraph.inlines);
      });
    });
    return { kind: "paragraph", inlines, list: null };
  });
}

/// @p blocks with every table flattened.
export function withoutTables(blocks: PastedBlock[]) {
  const result: PastedParagraph[] = [];
  for (const block of blocks) {
    if (block.kind === "table") {
      result.push(...flattened(block));
    } else {
      result.push(block);
    }
  }
  return result;
}

/// @p blocks with no picture, nor a paragraph that held nothing else.
export function withoutPictures(blocks: PastedBlock[]) {
  const strip = (paragraphs: PastedParagraph[]) =>
    paragraphs
      .map((paragraph) => ({
        ...paragraph,
        inlines: paragraph.inlines.filter((each) => each.kind !== "picture"),
        emptied: paragraph.inlines.some((each) => each.kind === "picture"),
      }))
      .filter((each) => each.inlines.length > 0 || !each.emptied);
  const result: PastedBlock[] = [];
  for (const block of blocks) {
    if (block.kind === "table") {
      result.push({
        ...block,
        cells: block.cells.map((row) => row.map(strip)),
      });
    } else {
      result.push(...strip([block]));
    }
  }
  return result;
}

class Reader {
  private readonly blocks: PastedBlock[] = [];
  private current: PastedParagraph | null = null;
  private readonly pictures: string[];
  /// How many blocks the walk is in. At 0 the space at either end is copied
  /// text, not what a block collapses.
  private depth = 0;

  constructor(pictures: string[]) {
    this.pictures = pictures;
  }

  read(element: Element) {
    this.children(element, { ...NOTHING_AROUND, fill: fillOf(element) });
    this.close();
    return this.blocks;
  }

  private children(element: Element, around: Around) {
    const style = getComputedStyle(element);
    for (const node of Array.from(element.childNodes)) {
      if (node.nodeType === 1) {
        this.element(node as HTMLElement, around);
      } else {
        this.text((node as Text).data, style, around);
      }
    }
  }

  private element(element: HTMLElement, around: Around) {
    const style = getComputedStyle(element);
    if (style.display === "none") {
      return;
    }
    if (element.tagName === "BR") {
      this.open(style, around).inlines.push({ kind: "break" });
      return;
    }
    if (element.dataset.tabs !== undefined) {
      const tabs = Math.min(Number(element.dataset.tabs), 20);
      this.add("\t".repeat(tabs), style, around);
      return;
    }
    if (element.dataset.picture !== undefined) {
      this.picture(element, style, around);
      return;
    }
    if (element.tagName === "TABLE") {
      this.close();
      this.table(element as HTMLTableElement, around);
      return;
    }
    const inline = /^(inline|contents|ruby)/.test(style.display);
    const lines = style.textDecorationLine || style.textDecoration;
    const fill = hexOver(style.backgroundColor, around.fill ?? PAGE);
    const inner: Around = {
      ...around,
      underline: around.underline || lines.includes("underline"),
      strikethrough: around.strikethrough || lines.includes("line-through"),
      link: around.link || element.dataset.link !== undefined,
      // a block's own is not that of its text
      highlight: inline ? (fill ?? around.highlight) : null,
      fill: fill ?? around.fill,
    };
    if (
      inline &&
      (style.verticalAlign === "super" || style.verticalAlign === "sub")
    ) {
      inner.position = style.verticalAlign;
      inner.size ??= getComputedStyle(element.parentElement!).fontSize;
    }
    if (element.tagName === "LI" || element.dataset.item !== undefined) {
      inner.item = { list: this.listOf(element, style), paragraph: null };
    }
    if (inline) {
      this.children(element, inner);
      return;
    }
    this.close();
    this.depth += 1;
    this.children(element, inner);
    this.close();
    this.depth -= 1;
  }

  private listOf(
    element: HTMLElement,
    style: CSSStyleDeclaration,
  ): ParagraphList | null {
    let ordered: boolean;
    let level: number;
    if (element.dataset.item !== undefined) {
      const stated = element.dataset.item.split(" ");
      ordered = stated[0] === "ordered";
      level = Number(stated[1]);
    } else {
      const shown = style.listStyleType;
      if (shown === "none") {
        return null;
      }
      ordered = !/^(disc|circle|square|disclosure-.*|["'].*)$/.test(shown);
      const stated =
        element.getAttribute("aria-level") ??
        element.getAttribute("data-aria-level");
      level = -1;
      if (stated !== null) {
        level = Number(stated) - 1;
      } else {
        for (let at = element.parentElement; at; at = at.parentElement) {
          level += /^[OU]L$/.test(at.tagName) ? 1 : 0;
        }
      }
    }
    return {
      type: ordered ? "ordered" : "unordered",
      level: Math.min(Math.max(Math.floor(level) || 0, 0), MAX_LEVEL),
    };
  }

  private open(style: CSSStyleDeclaration, around: Around) {
    if (this.current !== null) {
      return this.current;
    }
    const item = around.item;
    // a list item holds one paragraph here
    if (
      item !== null &&
      item.paragraph !== null &&
      item.paragraph === this.blocks[this.blocks.length - 1]
    ) {
      this.current = item.paragraph;
      this.current.inlines.push({ kind: "break" });
      return this.current;
    }
    const paragraph: PastedParagraph = {
      kind: "paragraph",
      inlines: [],
      list: item === null ? null : item.list,
    };
    const align = style.textAlign.replace("-webkit-", "");
    if (/^(left|center|right|justify)$/.test(align)) {
      paragraph.align = align as Alignment;
    } else if (align === "end") {
      paragraph.align = style.direction === "rtl" ? "left" : "right";
    }
    if (item !== null) {
      item.paragraph = paragraph;
    }
    this.blocks.push(paragraph);
    this.current = paragraph;
    return paragraph;
  }

  private close() {
    const paragraph = this.current;
    this.current = null;
    if (paragraph === null) {
      return;
    }
    const inlines = paragraph.inlines;
    const last = inlines[inlines.length - 1];
    // the last break of a block opens no line
    if (last?.kind === "break") {
      inlines.pop();
    } else if (last?.kind === "text" && this.depth > 0) {
      last.text = last.text.replace(/ $/, "");
      if (last.text === "") {
        inlines.pop();
      }
    }
    // Word writes an empty paragraph so
    if (
      inlines.length === 1 &&
      inlines[0].kind === "text" &&
      inlines[0].text === "\xa0"
    ) {
      inlines.pop();
    }
  }

  private text(data: string, style: CSSStyleDeclaration, around: Around) {
    const text = storable(data);
    if (/^(pre|break-spaces)/.test(style.whiteSpace)) {
      text.split(/\r\n|\r|\n/).forEach((line, index) => {
        if (index > 0) {
          this.open(style, around).inlines.push({ kind: "break" });
        }
        this.add(line, style, around);
      });
      return;
    }
    let collapsed = text.replace(/[ \t\r\n\f]+/g, " ");
    const inlines = this.current === null ? [] : this.current.inlines;
    const last = inlines[inlines.length - 1];
    if (
      (last === undefined && (this.depth > 0 || !/^ +\S/.test(text))) ||
      last?.kind === "break" ||
      (last?.kind === "text" && last.text.endsWith(" "))
    ) {
      collapsed = collapsed.replace(/^ /, "");
    }
    this.add(collapsed, style, around);
  }

  private add(text: string, style: CSSStyleDeclaration, around: Around) {
    if (text === "") {
      return;
    }
    const inlines = this.open(style, around).inlines;
    const own = this.styleOf(style, around);
    const last = inlines[inlines.length - 1];
    if (last?.kind === "text" && sameStyle(last.style, own)) {
      last.text += text;
    } else {
      inlines.push({ kind: "text", text, style: own });
    }
  }

  private styleOf(style: CSSStyleDeclaration, around: Around): TextStyle {
    const weight = style.fontWeight;
    const color = hexOf(style.color);
    const colored = color !== null && color !== UNSTATED.color && !around.link;
    const fill = around.fill;
    const highlight =
      around.highlight ??
      (colored && fill !== null && needsFill(color, fill) ? fill : null);
    const result: TextStyle = {
      bold: weight === "bold" || Number(weight) >= 600,
      italic: /^(italic|oblique)/.test(style.fontStyle),
      underline: around.underline && !around.link,
      strikethrough: around.strikethrough,
      position: around.position,
      // white is what browsers state for none
      highlight: highlight === "#ffffff" ? null : highlight,
    };
    if (colored) {
      result.color = color;
    }
    const size = parseFloat(around.size ?? style.fontSize);
    if (size > 0 && Math.abs(size - UNSTATED.size) > 0.005) {
      result.size = `${String(Math.max(Math.round(size * 7.5), 10) / 10)}pt`;
    }
    const font = firstFamily(style.fontFamily);
    if (font !== "" && !GENERIC.test(font)) {
      result.font = font;
    }
    return result;
  }

  private picture(
    element: HTMLElement,
    style: CSSStyleDeclaration,
    around: Around,
  ) {
    const file = /^data:(image\/[a-z]+);base64,([^]*)$/i.exec(
      this.pictures[Number(element.dataset.picture)],
    );
    if (file === null) {
      return;
    }
    const type = file[1].toLowerCase();
    const data = file[2].replace(/\s/g, "");
    const own =
      IMAGE_TYPES.includes(type) && data.length <= IMAGE_DATA_LIMIT
        ? imageSize(data, type)
        : null;
    if (own === null) {
      return;
    }
    let width = parseFloat(style.width) || 0;
    let height = parseFloat(style.height) || 0;
    if (width === 0) {
      width = height === 0 ? own.width : (height * own.width) / own.height;
    }
    if (height === 0) {
      height = (width * own.height) / own.width;
    }
    this.open(style, around).inlines.push({
      kind: "picture",
      picture: {
        data,
        type,
        width: centimetres(width),
        height: centimetres(height),
      },
    });
  }

  private table(table: HTMLTableElement, around: Around) {
    if (table.caption !== null) {
      this.element(table.caption, {
        ...NOTHING_AROUND,
        fill: fillOf(table),
      });
    }
    const rows = Array.from(table.rows).filter(
      (row) => getComputedStyle(row).display !== "none",
    );
    // a spreadsheet puts one cell so
    if (rows.length === 1 && rows[0].cells.length === 1) {
      const cell = rows[0].cells[0];
      this.children(cell, { ...around, fill: fillOf(cell) });
      this.close();
      return;
    }
    const cells: PastedParagraph[][][] = rows.map(() => []);
    rows.forEach((row, r) => {
      let column = 0;
      for (const cell of Array.from(row.cells)) {
        while (cells[r][column] !== undefined) {
          ++column;
        }
        // a row past the limit becomes text, where no span counts
        const wide = column > MAX_COLUMNS;
        const end =
          column +
          (wide ? 1 : Math.min(Number(cell.dataset.columns), MAX_COLUMNS + 1));
        const bottom = Math.min(
          rows.length,
          r + (wide ? 1 : Number(cell.dataset.rows)),
        );
        for (let below = r; below < bottom; ++below) {
          for (let at = column; at < end; ++at) {
            cells[below][at] = [];
          }
        }
        cells[r][column] = withoutTables(new Reader(this.pictures).read(cell));
        column = end;
      }
    });
    const width = cells.reduce((most, row) => Math.max(most, row.length), 0);
    if (width === 0) {
      return;
    }
    const made: PastedTable = {
      kind: "table",
      cells: cells.map((row) =>
        Array.from({ length: width }, (_, column) => row[column] ?? []),
      ),
    };
    if (rows.length > MAX_ROWS || width > MAX_COLUMNS) {
      this.blocks.push(...withoutTables([made]));
    } else {
      this.blocks.push(made);
    }
  }
}

/// Copies the children of @p source into @p copy, as `safeCopy` does.
function copyChildren(source: Element, copy: Element, pictures: string[]) {
  for (const node of Array.from(source.childNodes)) {
    if (node.nodeType === 3) {
      copy.appendChild(document.createTextNode((node as Text).data));
    } else if (node.nodeType === 1) {
      const child = safeCopy(node as Element, pictures);
      if (child !== null) {
        copy.appendChild(child);
      }
    }
  }
}

/// A copy of @p source to lay out, of what is known to load and run nothing.
/// The files of its pictures go to @p pictures.
function safeCopy(source: Element, pictures: string[]) {
  const style = source.getAttribute("style") ?? "";
  if (source.matches(DROPPED) || /mso-list:\s*ignore/i.test(style)) {
    return null;
  }
  const name = source.localName;
  const copy = document.createElement(
    source.matches(KEPT)
      ? name
      : /^(details|dialog|fieldset|form|summary)$/.test(name)
        ? "div"
        : "span",
  );
  for (const attribute of ATTRIBUTES) {
    if (source.hasAttribute(attribute)) {
      copy.setAttribute(attribute, source.getAttribute(attribute)!);
    }
  }
  if (name === "td" || name === "th") {
    // not laid out: a few cells may state millions of columns
    const cell = source as HTMLTableCellElement;
    copy.dataset.columns = String(cell.colSpan);
    copy.dataset.rows = String(cell.rowSpan);
  }
  const stated = (source as HTMLElement).style;
  for (const property of PROPERTIES) {
    copy.style.setProperty(property, stated.getPropertyValue(property));
  }

  if (name === "img") {
    for (const side of ["width", "height"] as const) {
      const length = source.getAttribute(side) ?? "";
      if (copy.style[side] === "" && /^\d+$/.test(length)) {
        copy.style[side] = `${length}px`;
      }
    }
    copy.style.display = "inline-block";
    copy.dataset.picture = String(
      pictures.push(source.getAttribute("src") ?? "") - 1,
    );
    return copy;
  }
  if (name === "a" && source.hasAttribute("href")) {
    copy.dataset.link = "";
  }
  const item = source.classList.contains("odr-list-item")
    ? ownItem(source)
    : wordItem(style, source);
  if (item !== null) {
    copy.dataset.item = item;
  }
  const tabs = /mso-tab-count:\s*(\d+)/i.exec(style);
  if (tabs !== null) {
    copy.dataset.tabs = tabs[1];
    return copy;
  }
  // spaces a browser would collapse, written as others
  if (
    source.classList.contains("Apple-converted-space") ||
    /mso-spacerun:\s*yes/i.test(style)
  ) {
    copy.style.whiteSpace = "pre";
    copy.textContent = source.textContent.replace(/\s/g, " ");
    return copy;
  }
  copyChildren(source, copy, pictures);
  return copy;
}

/// Drops the white space around the fragment the comments of a clipboard mark.
function trimFragment(body: Element) {
  let ended = false;
  for (const node of Array.from(body.childNodes)) {
    const comment = node.nodeType === 8 ? (node as Comment).data.trim() : "";
    if (comment === "StartFragment") {
      while (node.previousSibling?.nodeType === 3) {
        node.previousSibling.remove();
      }
    }
    ended ||= comment === "EndFragment";
    if (ended && node.nodeType === 3) {
      node.remove();
    }
  }
}

/// The paragraphs and tables of @p html. The browser lays a safe copy of it
/// out of sight, which is what resolves its style sheets. Nothing where it
/// cannot be read: a field named `style` hides that property of its form.
export function readHtml(html: string): PastedBlock[] {
  try {
    return read(html);
  } catch {
    return [];
  }
}

function read(html: string): PastedBlock[] {
  const source = new DOMParser().parseFromString(html, "text/html");
  const host = document.createElement("div");
  if (typeof host.attachShadow !== "function") {
    return [];
  }
  const root = host.attachShadow({ mode: "closed" });
  const sheets = [BASE_STYLE];
  for (const style of source.querySelectorAll("style")) {
    sheets.push(withoutLoads(style.textContent));
  }
  for (const sheet of sheets) {
    root.appendChild(document.createElement("style")).textContent = sheet;
  }
  trimFragment(source.body);
  const pictures: string[] = [];
  const body = document.createElement("div");
  copyChildren(source.body, body, pictures);
  root.appendChild(body);
  // not in the body, which is what is edited
  document.documentElement.appendChild(host);
  try {
    return new Reader(pictures).read(body);
  } finally {
    host.remove();
  }
}
