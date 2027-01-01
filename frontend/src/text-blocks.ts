// The text of the page as the boxes it flows in, which search matches within
// and read-aloud reads one at a time.

import type { Block, WalkerOptions } from "./odr.ts";

const inlineTags: Record<string, boolean> = {
  A: true,
  ABBR: true,
  AUDIO: true,
  B: true,
  BDI: true,
  BDO: true,
  BIG: true,
  BR: true,
  CITE: true,
  CODE: true,
  DATA: true,
  DEL: true,
  DFN: true,
  EM: true,
  FONT: true,
  I: true,
  IMG: true,
  INS: true,
  KBD: true,
  LABEL: true,
  MARK: true,
  Q: true,
  S: true,
  SAMP: true,
  SMALL: true,
  SPAN: true,
  STRONG: true,
  SUB: true,
  SUP: true,
  TIME: true,
  U: true,
  VAR: true,
  VIDEO: true,
  WBR: true,
};

// Whether an element flows inline, from its own style, the one class the
// frontend css makes a block of, and its tag. Not `getComputedStyle`,
// which computes the style of a whole chunk the browser does not lay out.
// An svg element and a custom element other than `x-p` flow inline, as in
// the browser.
function isInline(element: HTMLElement) {
  const display = element.style.display;
  if (display !== "") {
    return display.startsWith("inline") || display === "contents";
  }
  if (element.namespaceURI !== "http://www.w3.org/1999/xhtml") {
    return true;
  }
  if (element.classList.contains("odr-sheet-raised-box")) {
    return false;
  }
  const name = element.nodeName;
  return inlineTags[name] || (name.includes("-") && name !== "X-P");
}

// The box a node flows in. Text under one reads as a run; text under two
// does not, and a keyword must not match across the break between them.
export function blockOf(node: Node) {
  let element = node.parentElement;
  while (element !== null && isInline(element)) {
    element = element.parentElement;
  }
  return element;
}

// `aria-hidden` keeps a pdf's glyph layer out, which repeats the text of
// its text layer. The numbers and letters of a sheet label its rows and
// columns; they are not its content. Nor is text the document hides.
export function hidden(element: Element) {
  const name = element.nodeName;
  return (
    name === "SCRIPT" ||
    name === "STYLE" ||
    ((element as HTMLElement).hidden as boolean) ||
    element.getAttribute("aria-hidden") === "true" ||
    (name === "TH" &&
      (element.classList.contains("odr-sheet-row-header") ||
        element.classList.contains("odr-sheet-column-header")))
  );
}

/// A walker over the text nodes under @p root in document order. Of
/// @p options, `reject(element)` leaves out a subtree beside what `hidden`
/// does, and `atom(element)` answers the text an element without text stands
/// for, null for none, which the walker then visits as it does a text node.
export function walker(root: Node, options?: WalkerOptions | null) {
  const reject = options?.reject ?? null;
  const atom = options?.atom ?? null;
  return document.createTreeWalker(
    root,
    NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT,
    {
      acceptNode(node) {
        if (node.nodeType === Node.TEXT_NODE) {
          return node.nodeValue!.length > 0
            ? NodeFilter.FILTER_ACCEPT
            : NodeFilter.FILTER_REJECT;
        }
        if (hidden(node as Element) || reject?.(node as Element)) {
          return NodeFilter.FILTER_REJECT;
        }
        return atom !== null && atom(node as Element) !== null
          ? NodeFilter.FILTER_ACCEPT
          : NodeFilter.FILTER_SKIP;
      },
    },
  );
}

/// The text a node the walker visits stands for.
export function textOf(node: Node, options?: WalkerOptions | null): string {
  return node.nodeType === Node.TEXT_NODE
    ? node.nodeValue!
    : options!.atom!(node as Element)!;
}

/// Adds the @p text @p node stands for to the end of @p block.
export function append<T>(
  block: { text: string; pieces: { node: T; begin: number; end: number }[] },
  node: T,
  text: string,
) {
  const begin = block.text.length;
  block.pieces.push({ node, begin, end: begin + text.length });
  block.text += text;
}

/// Every block under @p root: its text, and the piece of it each node the
/// walker visits contributed, `[begin, end)`. A pdf writes a word per span
/// and a slide a run per span, so a block of several pieces is the
/// ordinary case.
export function collect(root: Node, options?: WalkerOptions | null) {
  const walk = walker(root, options);
  const result: Block[] = [];
  let block: Element | null = null;
  let open: Block | null = null;
  for (let node = walk.nextNode(); node !== null; node = walk.nextNode()) {
    const owner = blockOf(node);
    if (open === null || owner !== block) {
      open = { text: "", pieces: [] };
      block = owner;
      result.push(open);
    }
    append(open, node, textOf(node, options));
  }
  return result;
}
