// Text counted by its leaves: its characters, what counts as one, and the
// unloaded chunks, which state how many they hold.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

/// What a text is counted by: a text node, an atom or an unloaded chunk.
export type Leaf = Text | Element;

export interface LeafPoint {
  leaf: Leaf;
  offset: number;
}

/// A place in the text: `offset` into the block at `index`, `y` of the line
/// there above the viewport.
export interface TextPlace {
  blocks: Element[];
  index: number;
  offset: number;
  y: number;
}

// What has no text of its own and counts as one character.
export function isAtom(node: Node): boolean {
  return /^(BR|IMG|VIDEO|AUDIO|CANVAS|OBJECT|svg)$/.test(node.nodeName);
}

export function skips(node: Node): boolean {
  return node.nodeType === Node.TEXT_NODE
    ? /^\s*\n\s*$/.test(node.nodeValue!)
    : /^(SCRIPT|STYLE|TEMPLATE)$/.test(node.nodeName);
}

// A chunk of a text file that has not loaded, which states its length.
export function isUnloaded(node: Node): boolean {
  return (
    node.nodeType === Node.ELEMENT_NODE &&
    (node as Element).hasAttribute("data-odr-chunk-src") &&
    (node as Element).hasAttribute("data-odr-chunk-length")
  );
}

export function sizeOf(leaf: Leaf): number {
  return leaf.nodeType === Node.TEXT_NODE
    ? (leaf as Text).length
    : isUnloaded(leaf)
      ? Number((leaf as Element).getAttribute("data-odr-chunk-length"))
      : 1;
}

// Calls @p visit with the text nodes, atoms and unloaded chunks under
// @p element in order, until it answers true.
export function eachLeaf(
  element: Element,
  visit: (leaf: Leaf) => boolean | void,
) {
  const walk = document.createTreeWalker(
    element,
    NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT,
    {
      acceptNode(node) {
        if (
          skips(node) ||
          (node.parentNode !== element && isAtom(node.parentNode!))
        ) {
          return NodeFilter.FILTER_REJECT;
        }
        return node.nodeType === Node.TEXT_NODE ||
          isAtom(node) ||
          isUnloaded(node)
          ? NodeFilter.FILTER_ACCEPT
          : NodeFilter.FILTER_SKIP;
      },
    },
  );
  while (walk.nextNode() !== null) {
    if (visit(walk.currentNode as Leaf)) {
      return;
    }
  }
}

export function textLength(element: Element): number {
  let length = 0;
  eachLeaf(element, (leaf) => {
    length += sizeOf(leaf);
  });
  return length;
}

// The leaf under @p element the character @p offset is in, the last one for
// an offset past the end.
export function leafAt(element: Element, offset: number): LeafPoint | null {
  let found: LeafPoint | null = null;
  eachLeaf(element, (leaf) => {
    found = { leaf, offset: Math.min(offset, sizeOf(leaf) - 1) };
    offset -= sizeOf(leaf);
    return offset < 0;
  });
  return found;
}

// The index in @p blocks of the one the text position @p text is in, and the
// offset in it.
export function blockAt(blocks: Element[], text: number): TextPlace | null {
  let last: TextPlace | null = null;
  for (let i = 0; i < blocks.length; ++i) {
    const length = textLength(blocks[i]);
    if (length > 0) {
      if (text < length) {
        return { blocks, index: i, offset: text, y: 0 };
      }
      last = { blocks, index: i, offset: length - 1, y: 0 };
    }
    text -= length;
  }
  return last;
}

export class Leaves extends Part<Viewport> {
  // The blocks of the text this view shows, in order, or null in a view of
  // pages. Those of a text document are the ones `pagination.js` lays out.
  textBlocks(): Element[] | null {
    const original = this.context.find(".odr-pagination-original");
    if (original === null) {
      const plain = this.context.find(".odr-text-body, .odr-xml");
      return plain === null ? null : [plain];
    }
    const blocks: Element[] = [];
    original
      .querySelectorAll(".odr-text-flow, .odr-page-inner")
      .forEach((container) => {
        const content =
          container.querySelector(":scope > .odr-page-body") ?? container;
        Array.from(content.children).forEach((child) => {
          if (
            !skips(child) &&
            !child.matches(".odr-page-header, .odr-page-footer")
          ) {
            blocks.push(child);
          }
        });
      });
    return blocks;
  }
}
