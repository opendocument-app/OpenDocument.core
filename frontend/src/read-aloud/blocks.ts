// The walk over the text of the page, a block at a time.

import type { Context } from "../lifecycle.ts";
import type { WalkerOptions } from "../odr.ts";
import { blockOf, hidden, textOf, walker } from "../text-blocks.ts";
import { ReadBlock } from "./utterances.ts";

const CHUNK_TIMEOUT = 10000;

// what the renderer writes where the document describes no picture
const PLACEHOLDER =
  /^(Error: image not found or unsupported|external image not loaded)?$/;

// Headers and footers are left out, and a list's markers: a voice
// spells a bullet's glyph, and runs a number into the item's first word.
const SILENT =
  ".odr-page-header, .odr-page-footer, .odr-pagination-header, .odr-pagination-footer, .odr-list-marker";

export function reject(element: Element) {
  return (
    element.matches(SILENT) || (element as HTMLElement).style.display === "none"
  );
}

export function pending(node: Node) {
  return (
    node.nodeType === Node.ELEMENT_NODE &&
    (node as Element).hasAttribute("data-odr-chunk-src")
  );
}

// A picture is read by its description, a line break as the space it
// shows. A chunk that has not loaded is visited for nothing, so the walk
// can load it before it goes on.
export function atom(element: Element) {
  if (pending(element)) {
    return "";
  }
  if (element.nodeName === "BR") {
    return " ";
  }
  if (element.nodeName === "IMG") {
    const alt = (element.getAttribute("alt") || "").trim();
    return PLACEHOLDER.test(alt) ? null : ` ${alt} `;
  }
  return null;
}

const options: WalkerOptions = { reject, atom };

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
    if (hidden(element) || reject(element)) {
      return false;
    }
  }
  return true;
}

function visited(node: Node) {
  return node.nodeType === Node.TEXT_NODE
    ? node.nodeValue !== ""
    : atom(node as Element) !== null;
}

/// The first node of the block @p node is in, @p walk left somewhere before.
function startOf(walk: TreeWalker, node: Node) {
  const owner = blockOf(node);
  let first = node;
  walk.currentNode = node;
  for (
    let back = walk.previousNode();
    back !== null && !pending(back) && blockOf(back) === owner;
    back = walk.previousNode()
  ) {
    first = back;
  }
  return first;
}

/// Moves a walk on to the next node it visits, null at the end.
type Step = (walk: TreeWalker, forward: boolean) => Node | null;

/// The blocks with words under @p root, whose chunks it loads on the way.
export class Blocks {
  private readonly context: Context;
  private readonly root: Element;

  constructor(context: Context, root: Element) {
    this.context = context;
    this.root = root;
  }

  holds(node: Node) {
    return node.isConnected && this.root.contains(node);
  }

  async after(block: ReadBlock | null): Promise<ReadBlock | null> {
    return this.find((step) => this.grow(step, this.next(step, block)));
  }

  /// The block @p node is in, from its start, or the first after it.
  async at(node: Node): Promise<ReadBlock | null> {
    if (pending(node)) {
      await this.load(node);
    }
    return this.find((step) => {
      const walk = this.from(node);
      const first = visited(node) && !pending(node) ? node : step(walk, true);
      if (first === null) {
        return null;
      }
      const block = this.read(step, startOf(walk, first));
      return this.grow(
        step,
        block.blankFrom(0) ? this.next(step, block) : block,
      );
    });
  }

  /// The block before the one @p first begins.
  async before(first: Node): Promise<ReadBlock | null> {
    return this.find((step) => {
      const walk = this.from(first);
      for (
        let node = step(walk, false);
        node !== null;
        node = step(walk, false)
      ) {
        const block = this.read(step, startOf(walk, node));
        if (!block.blankFrom(0)) {
          return this.grow(step, block);
        }
        walk.currentNode = block.first;
      }
      return null;
    });
  }

  /// What @p search answers, which runs again once a chunk it came to has
  /// loaded: no edit comes in the middle of a walk. A chunk that does not load
  /// is passed over.
  private async find<T>(search: (step: Step) => T): Promise<T> {
    const tried = new Set<Node>();
    for (;;) {
      let missing: Node | null = null;
      const found = search((walk, forward) => {
        let node: Node | null = null;
        do {
          node = forward ? walk.nextNode() : walk.previousNode();
        } while (node !== null && pending(node) && tried.has(node));
        if (missing === null && node !== null && pending(node)) {
          missing = node;
        }
        return missing === null ? node : null;
      });
      if (missing === null) {
        return found;
      }
      tried.add(missing);
      await this.load(missing);
    }
  }

  private load(chunk: Node): Promise<void> {
    const chunks = this.context.parts.chunks;
    if (chunks === undefined) {
      return Promise.resolve();
    }
    return new Promise<void>((resolve) => {
      const timer = this.context.timeout(resolve, CHUNK_TIMEOUT);
      function finished() {
        timer();
        resolve();
      }
      chunks.load(chunk as Element).then(finished, finished);
    });
  }

  private from(node: Node) {
    const walk = walker(this.root, options);
    walk.currentNode = node;
    return walk;
  }

  /// The block @p first begins: the nodes after it that flow in the same box.
  private read(step: Step, first: Node): ReadBlock {
    const walk = this.from(first);
    const owner = blockOf(first)!;
    const block = new ReadBlock(owner);
    for (
      let node: Node | null = first;
      node !== null && blockOf(node) === owner;
      node = step(walk, true)
    ) {
      block.add(node, textOf(node, options));
    }
    return block;
  }

  /// The block after @p block, or the first one.
  private next(step: Step, block: ReadBlock | null): ReadBlock | null {
    const walk = this.from(this.root);
    // what a search's marks or an edit split off its end since is still of it
    let passed: (node: Node) => boolean = () => false;
    if (block !== null && this.holds(block.last)) {
      const owner = blockOf(block.last);
      walk.currentNode = block.last;
      passed = (node) => blockOf(node) === owner;
    } else if (block !== null) {
      const owner = block.lastOwner;
      if (!this.holds(owner)) {
        // an edit took it away, so there is nothing to go on from
        return null;
      }
      walk.currentNode = owner;
      passed = (node) => owner.contains(node);
    }
    let node = step(walk, true);
    while (node !== null && passed(node)) {
      node = step(walk, true);
    }
    while (node !== null) {
      const found = this.read(step, node);
      if (!found.blankFrom(0)) {
        return found;
      }
      walk.currentNode = found.last;
      node = step(walk, true);
    }
    return null;
  }

  /// A line of a pdf or of a plain-text file is no paragraph: the lines that
  /// follow on in the same box are read with it, to the end of a sentence.
  private grow(step: Step, block: ReadBlock | null): ReadBlock | null {
    while (
      block?.lastOwner.matches(".sel > *, .odr-text-lines > *") &&
      !block.complete
    ) {
      const line = this.next(step, block);
      if (line?.owners[0] !== block.lastOwner.nextElementSibling) {
        break;
      }
      block.join(line!);
    }
    return block;
  }
}
