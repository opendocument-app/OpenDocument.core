// The walk over the text of the page, a block at a time.

import { odr } from "../odr.ts";
import type { WalkerOptions } from "../odr.ts";
import { LIMIT, part, SENTENCE_END } from "./parts.ts";
import type { Part, ReadBlock } from "./parts.ts";

const CHUNK_TIMEOUT = 10000;

// what the renderer writes where the document describes no picture
const PLACEHOLDERS: Record<string, boolean> = {
  "Error: image not found or unsupported": true,
  "external image not loaded": true,
};
const MARGINALS =
  ".odr-page-header, .odr-page-footer, .odr-pagination-header, .odr-pagination-footer";

export const blocks = odr.blocks;

// Headers and footers are left out, and a list's markers: a voice
// spells a bullet's glyph, and runs a number into the item's first word.
export function reject(element: Element) {
  return (
    ((element as HTMLElement).hidden as boolean) ||
    (element as HTMLElement).style.display === "none" ||
    element.matches(MARGINALS) ||
    element.classList.contains("odr-list-marker")
  );
}

// A picture is read by its description, a line break as the space it
// shows. A chunk that has not loaded is visited for nothing, so the walk
// can load it before it goes on.
export function atom(element: Element) {
  if (element.hasAttribute("data-odr-chunk-src")) {
    return "";
  }
  if (element.nodeName === "BR") {
    return " ";
  }
  if (element.nodeName === "IMG") {
    const alt = (element.getAttribute("alt") || "").trim();
    return alt === "" || PLACEHOLDERS[alt] === true ? null : ` ${alt} `;
  }
  return null;
}

const options: WalkerOptions = { reject, atom };

export function pending(node: Node) {
  return (
    node.nodeType === Node.ELEMENT_NODE &&
    (node as Element).hasAttribute("data-odr-chunk-src")
  );
}

function lastDescendant(node: Node) {
  while (node.lastChild !== null) {
    node = node.lastChild;
  }
  return node;
}

function loadChunk(chunk: Element): Promise<void> {
  if (odr.chunks === undefined || typeof odr.chunks.load !== "function") {
    return Promise.resolve();
  }
  return new Promise<void>((resolve) => {
    const timer = setTimeout(resolve, CHUNK_TIMEOUT);
    function finished() {
      clearTimeout(timer);
      resolve();
    }
    odr.chunks.load(chunk).then(finished, finished);
  });
}

/// The next node @p walk visits, a chunk that has not loaded loaded first
/// and walked into. A chunk that does not load is passed over.
function step(walk: TreeWalker, forward: boolean): Promise<Node | null> {
  const node = forward ? walk.nextNode() : walk.previousNode();
  if (node === null || !pending(node)) {
    return Promise.resolve(node);
  }
  return loadChunk(node as Element).then(() => {
    walk.currentNode = node;
    if (!forward && !pending(node)) {
      // into it from its end
      const inner = blocks.walker(node, options);
      let last: Node | null = null;
      for (
        let each = inner.nextNode();
        each !== null;
        each = inner.nextNode()
      ) {
        last = each;
      }
      if (last !== null) {
        walk.currentNode = last;
        return last;
      }
    }
    return step(walk, forward);
  });
}

/// Whether the walk over @p root visits @p node.
export function readable(root: Element, node: Node) {
  if (!root.contains(node)) {
    return false;
  }
  for (
    let element = node.parentElement;
    element !== null && element !== root;
    element = element.parentElement
  ) {
    if (blocks.hidden(element) || reject(element)) {
      return false;
    }
  }
  return true;
}

function visited(node: Node) {
  return node.nodeType === Node.TEXT_NODE
    ? node.nodeValue!.length > 0
    : atom(node as Element) !== null;
}

/// The block @p first begins, @p walk standing on it: the nodes after it
/// that flow in the same box.
function blockFrom(walk: TreeWalker, first: Node) {
  const owner = blocks.blockOf(first);
  const block: ReadBlock = {
    owners: [owner],
    text: "",
    pieces: [],
    first,
    last: first,
  };
  function add(node: Node) {
    const text = blocks.textOf(node, options);
    block.pieces.push({
      node,
      begin: block.text.length,
      end: block.text.length + text.length,
    });
    block.text += text;
    block.last = node;
  }
  add(first);
  function more(): Promise<ReadBlock> {
    return step(walk, true).then((node) => {
      if (node === null || blocks.blockOf(node) !== owner) {
        return block;
      }
      add(node);
      return more();
    });
  }
  return more();
}

/// The first block with words after @p after, a node in @p root, or from
/// the start of @p root where it is null.
export function blockAfter(
  root: Element,
  after: Node | null,
): Promise<ReadBlock | null> {
  const walk = blocks.walker(root, options);
  if (after !== null) {
    walk.currentNode = after;
  }
  return step(walk, true).then((node) => {
    if (node === null) {
      return null;
    }
    return blockFrom(walk, node).then((block) =>
      block.text.trim() === "" ? blockAfter(root, block.last) : block,
    );
  });
}

/// The block @p node is in, from its start, or the first after it; one
/// without words passed over unless @p empty.
export function blockAt(
  root: Element,
  node: Node,
  empty?: boolean,
): Promise<ReadBlock | null> {
  const walk = blocks.walker(root, options);
  walk.currentNode = node;
  // a chunk that has not loaded is walked into once it has
  const found =
    visited(node) && !pending(node)
      ? Promise.resolve(node)
      : (pending(node) ? loadChunk(node as Element) : Promise.resolve()).then(
          () => {
            walk.currentNode = node;
            return step(walk, true);
          },
        );
  return found.then((first) => {
    if (first === null) {
      return null;
    }
    const owner = blocks.blockOf(first);
    walk.currentNode = first;
    for (
      let back = walk.previousNode();
      back !== null && !pending(back) && blocks.blockOf(back) === owner;
      back = walk.previousNode()
    ) {
      first = back;
    }
    walk.currentNode = first;
    return blockFrom(walk, first).then((block) =>
      block.text.trim() === "" && !empty ? blockAfter(root, block.last) : block,
    );
  });
}

/// The block with words before the one @p first begins.
export function blockBefore(root: Element, first: Node) {
  const walk = blocks.walker(root, options);
  walk.currentNode = first;
  function back(): Promise<ReadBlock | null> {
    return step(walk, false).then((node) => {
      if (node === null) {
        return null;
      }
      return blockAt(root, node, true).then((block) => {
        if (block === null || block.text.trim() !== "") {
          return block;
        }
        walk.currentNode = block.first;
        return back();
      });
    });
  }
  return back();
}

/// A line of a pdf or of a plain-text file is no paragraph: the lines
/// that follow on in the same box are read with it, up to the end of a
/// sentence.
function lineOf(owner: Element | null) {
  const parent = owner === null ? null : owner.parentElement;
  return (
    parent !== null &&
    (parent.classList.contains("sel") ||
      parent.classList.contains("odr-text-lines"))
  );
}

export function grow(
  root: Element,
  given: ReadBlock | null,
): ReadBlock | null | Promise<ReadBlock | null> {
  if (given === null || !lineOf(given.owners[0])) {
    return Promise.resolve(given);
  }
  const block = given;
  function more(): ReadBlock | Promise<ReadBlock> {
    if (SENTENCE_END.test(block.text) || block.text.length >= LIMIT) {
      return block;
    }
    return blockAfter(root, block.last).then((next) => {
      const line = block.owners[block.owners.length - 1];
      if (next === null || next.owners[0] !== line!.nextElementSibling) {
        return block;
      }
      if (!/[-\s]$/.test(block.text)) {
        block.pieces.push({
          node: null,
          begin: block.text.length,
          end: block.text.length + 1,
        });
        block.text += " ";
      }
      const base = block.text.length;
      next.pieces.forEach((piece) => {
        block.pieces.push({
          node: piece.node,
          begin: base + piece.begin,
          end: base + piece.end,
        });
      });
      block.text += next.text;
      block.owners.push(next.owners[0]);
      block.last = next.last;
      return more();
    });
  }
  return more();
}

/// The last node of the box @p block ends in, which a search's marks or an
/// edit may have split further since.
function tailOf(root: Element, block: ReadBlock) {
  let last = block.last;
  const owner = blocks.blockOf(last);
  const walk = blocks.walker(root, options);
  walk.currentNode = last;
  for (let next = walk.nextNode(); next !== null; next = walk.nextNode()) {
    if (pending(next) || blocks.blockOf(next) !== owner) {
      break;
    }
    last = next;
  }
  return last;
}

/// Where the walk goes on after @p block. Undefined where an edit took
/// away all of it, so there is nothing to go on from.
function resume(root: Element, block: ReadBlock) {
  if (block.last.isConnected && root.contains(block.last)) {
    return tailOf(root, block);
  }
  const owner = block.owners[block.owners.length - 1];
  return owner !== null && owner.isConnected && root.contains(owner)
    ? lastDescendant(owner)
    : undefined;
}

/// The utterance after @p utterance, null at the end.
export function after(root: Element, utterance: Part): Promise<Part | null> {
  const block = utterance.block;
  if (block.text.slice(utterance.to).trim() !== "") {
    return Promise.resolve(part(block, utterance.to));
  }
  const from = resume(root, block);
  if (from === undefined) {
    return Promise.resolve(null);
  }
  return blockAfter(root, from)
    .then((next) => grow(root, next))
    .then((next) => (next === null ? null : part(next, 0)));
}
