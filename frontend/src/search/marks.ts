// Marking a keyword in the page.

import { odr } from "../odr.ts";
import type { BlockPiece, WalkerOptions } from "../odr.ts";
import { find, fold } from "./fold.ts";

export interface MarkedHit {
  marks: HTMLElement[];
  chunk?: undefined;
}

interface FoldedPiece extends BlockPiece {
  map: number[] | null;
}

interface FoldedBlock {
  text: string;
  pieces: FoldedPiece[];
}

/// The part `[from, to)` of a text node a hit covers.
interface Slice {
  node: Text;
  from: number;
  to: number;
}

// A search's own marks are not text it searches: a chunk that loads while
// a keyword is highlighted is marked beside the marks of the others. A line
// break stands between two words.
const options: WalkerOptions = {
  reject(element) {
    return element.nodeName === "MARK";
  },
  atom(element) {
    return element.nodeName === "BR" ? " " : null;
  },
};

// One folded string per block (`odr.blocks`), each piece of it mapped back
// onto the text node it came from.
function blocks(root: Node) {
  return odr.blocks.collect(root, options).map((block) => {
    const folded: FoldedBlock = { text: "", pieces: [] };
    block.pieces.forEach((piece) => {
      const text = fold(odr.blocks.textOf(piece.node, options));
      folded.pieces.push({
        node: piece.node,
        begin: folded.text.length,
        end: folded.text.length + text.text.length,
        map: text.map,
      });
      folded.text += text.text;
    });
    return folded;
  });
}

// Wraps `[from, to)` of a text node. Applied back to front within a node, so
// the split never moves an offset still to be used.
function wrap(node: Text, from: number, to: number) {
  const match = node.splitText(from);
  match.splitText(to - from);
  const mark = document.createElement("mark");
  mark.className = "highlight";
  match.parentNode!.replaceChild(mark, match);
  mark.appendChild(match);
  return mark;
}

// Every occurrence in `block`, each as the slices of the text nodes it
// covers. Collected before anything is wrapped, because wrapping splits the
// nodes the offsets are measured in.
function findIn(block: FoldedBlock, needle: string) {
  const found: Slice[][] = [];
  let at = find(block.text, needle, 0);
  while (at !== -1) {
    const end = at + needle.length;
    const slices: Slice[] = [];
    for (let i = 0; i < block.pieces.length; ++i) {
      const piece = block.pieces[i];
      if (
        piece.end <= at ||
        piece.begin >= end ||
        piece.node.nodeType !== Node.TEXT_NODE
      ) {
        continue;
      }
      const from = Math.max(at, piece.begin) - piece.begin;
      const to = Math.min(end, piece.end) - piece.begin;
      slices.push({
        node: piece.node as Text,
        from: piece.map === null ? from : piece.map[from],
        to: piece.map === null ? to : piece.map[to],
      });
    }
    if (slices.length > 0) {
      found.push(slices);
    }
    at = find(block.text, needle, end);
  }
  return found;
}

// Marks every occurrence of `keyword` under `root` and returns the hits in
// reading order.
export function markIn(root: Node, keyword: string) {
  const result: MarkedHit[] = [];
  blocks(root).forEach((block) => {
    const found = findIn(block, keyword);
    // Wrapped back to front: an offset still to be used sits before the split
    // that would move it. The marks are collected back into reading order.
    const wrapped: MarkedHit[] = [];
    for (let i = found.length - 1; i >= 0; --i) {
      const marks: HTMLElement[] = [];
      for (let j = found[i].length - 1; j >= 0; --j) {
        const slice = found[i][j];
        marks.push(wrap(slice.node, slice.from, slice.to));
      }
      wrapped.push({ marks: marks.reverse() });
    }
    for (let i = wrapped.length - 1; i >= 0; --i) {
      result.push(wrapped[i]);
    }
  });
  return result;
}
