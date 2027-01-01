// The hits of a search in document order, and the one selected.

import type { MarkedHit } from "./marks.ts";

/// The hits of a chunk that has not loaded, which the index counted
/// (`lazy-loading.md` decision 4).
export interface CountedHit {
  marks?: undefined;
  chunk: Element;
  count: number;
}

export type Hit = MarkedHit | CountedHit;

/// Where a hit is: its first mark, or its chunk.
export function nodeOf(hit: Hit): Element {
  return hit.marks !== undefined ? hit.marks[0] : hit.chunk;
}

function precedes(a: Node, b: Node) {
  return (
    (a.compareDocumentPosition(b) & Node.DOCUMENT_POSITION_FOLLOWING) !== 0
  );
}

function weight(hit: Hit) {
  return hit.marks !== undefined ? 1 : hit.count;
}

export class Hits {
  /// One for a hit in the DOM, or for all of a chunk that has not loaded.
  entries: Hit[];
  /// The number of hits.
  total: number;
  /// The place of the selected one among all, -1 for none.
  current = -1;
  /// The entry it is of, and which hit of that it is.
  selected: Hit | null = null;
  private ordinal = 0;

  constructor(marked: MarkedHit[] = []) {
    this.entries = marked;
    this.total = marked.length;
  }

  /// The place of the first hit of the entry at @p index.
  private placeOf(index: number) {
    return this.entries
      .slice(0, index)
      .reduce((place, hit) => place + weight(hit), 0);
  }

  // after `entries` changed around the selected one, which stays selected
  private recount() {
    this.total = this.placeOf(this.entries.length);
    this.current =
      this.selected === null
        ? -1
        : this.placeOf(this.entries.indexOf(this.selected)) + this.ordinal;
  }

  select(place: number) {
    let first = 0;
    let i = 0;
    while (first + weight(this.entries[i]) <= place) {
      first += weight(this.entries[i++]);
    }
    this.current = place;
    this.selected = this.entries[i];
    this.ordinal = place - first;
  }

  /// Adds @p counted, in document order too.
  merge(counted: CountedHit[]) {
    const merged: Hit[] = [];
    let j = 0;
    this.entries.forEach((hit) => {
      while (j < counted.length && !precedes(nodeOf(hit), nodeOf(counted[j]))) {
        merged.push(counted[j++]);
      }
      merged.push(hit);
    });
    this.entries = merged.concat(counted.slice(j));
    this.recount();
  }

  /// Puts @p found, the hits in @p chunk as it loaded, in place of those counted
  /// for it, and selects one of them where one of those was. False where there
  /// was none and is none.
  replace(chunk: Element, found: MarkedHit[]): boolean {
    let at = this.entries.findIndex((hit) => hit.chunk === chunk);
    const counted = at !== -1;
    if (!counted) {
      if (found.length === 0) {
        return false;
      }
      // it loaded before the index counted it
      at = this.placeFor(chunk);
    }
    const again = counted && this.selected === this.entries[at];
    this.entries = this.entries
      .slice(0, at)
      .concat(found, this.entries.slice(counted ? at + 1 : at));
    if (again) {
      this.selected = null;
    }
    this.recount();
    if (again && this.total > 0) {
      // it may hold fewer than the index counted
      const offset = Math.max(Math.min(this.ordinal, found.length - 1), 0);
      this.select(Math.min(this.placeOf(at) + offset, this.total - 1));
    }
    return true;
  }

  /// The index of the first entry after @p node, in few calls to the DOM.
  private placeFor(node: Node) {
    let low = 0;
    let high = this.entries.length;
    while (low < high) {
      const middle = (low + high) >> 1;
      if (precedes(nodeOf(this.entries[middle]), node)) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    return low;
  }
}
