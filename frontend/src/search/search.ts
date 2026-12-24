// `odr.search`: finding a keyword, and stepping through its hits.

import type { PendingChunk } from "../odr.ts";
import { count, fold, foldText } from "./fold.ts";
import { markIn } from "./marks.ts";
import type { MarkedHit } from "./marks.ts";
import { Installed } from "../lifecycle.ts";

interface CountedHit {
  marks?: undefined;
  chunk: Element;
  count: number;
}

type Hit = MarkedHit | CountedHit;

/// What tells where a hit is.
type HitPlace =
  Pick<MarkedHit, "marks" | "chunk"> | Pick<CountedHit, "marks" | "chunk">;

function nodeOf(hit: HitPlace) {
  return hit.marks !== undefined ? hit.marks[0] : hit.chunk;
}

function precedes(a: HitPlace, b: HitPlace) {
  const position = nodeOf(a).compareDocumentPosition(nodeOf(b));
  return (position & Node.DOCUMENT_POSITION_FOLLOWING) !== 0;
}

function weight(hit: Hit) {
  return hit.marks !== undefined ? 1 : hit.count;
}

export class Search extends Installed {
  // The hits in document order: `{marks}` for a hit in the DOM, and
  // `{chunk, count}` for the hits of a chunk that has not loaded, which the
  // index counted (`lazy-loading.md` decision 4). `total` is the number of
  // hits, and `current` the place of the selected one among them, which is
  // `currentEntry` and the hit `currentOrdinal` of it.
  private hits: Hit[] = [];
  private total = 0;
  private current = -1;
  private currentEntry: Hit | null = null;
  private currentOrdinal = 0;
  private keyword = "";
  private complete = true;
  private generation = 0;
  private done: ((found: number | null) => void)[] = [];

  // The place of the first hit of `entry` among all hits.
  private placeOf(entry: Hit) {
    let place = 0;
    for (let i = 0; i < this.hits.length && this.hits[i] !== entry; ++i) {
      place += weight(this.hits[i]);
    }
    return place;
  }

  // `total` and `current` again, after `hits` changed around the selected
  // entry, which stays selected.
  private recount() {
    this.total = 0;
    for (let i = 0; i < this.hits.length; ++i) {
      this.total += weight(this.hits[i]);
    }
    this.current =
      this.currentEntry === null
        ? -1
        : this.placeOf(this.currentEntry) + this.currentOrdinal;
  }

  private resolveDone(found: number | null) {
    const waiting = this.done;
    this.done = [];
    waiting.forEach((resolve) => {
      resolve(found);
    });
  }

  private notify() {
    this.context.emit("onSearchChange", {
      count: this.total,
      current: this.current,
      complete: this.complete,
    });
    if (this.complete) {
      this.resolveDone(this.total);
    }
  }

  // Adds the hits that the text of the chunks that have not loaded holds.
  // Both lists are in document order, so they merge.
  private finish(pending: PendingChunk[]) {
    const counted: CountedHit[] = [];
    pending.forEach((chunk) => {
      if (chunk.text === null) {
        return;
      }
      const text = chunk.folded ? chunk.text : foldText(chunk.text);
      const found = count(text, this.keyword);
      if (found > 0) {
        counted.push({ chunk: chunk.chunk, count: found });
      }
    });
    const merged: Hit[] = [];
    let i = 0;
    let j = 0;
    while (i < this.hits.length || j < counted.length) {
      const fromHits =
        j === counted.length ||
        (i < this.hits.length && precedes(this.hits[i], counted[j]));
      merged.push(fromHits ? this.hits[i++] : counted[j++]);
    }
    this.hits = merged;
    this.complete = true;
    this.recount();
    if (this.currentEntry === null && this.total > 0) {
      this.select(0);
    }
    this.notify();
  }

  private select(index: number) {
    if (this.currentEntry !== null && this.currentEntry.marks !== undefined) {
      this.currentEntry.marks.forEach((mark) => {
        mark.classList.remove("current");
      });
    }
    let place = 0;
    let i = 0;
    while (place + weight(this.hits[i]) <= index) {
      place += weight(this.hits[i++]);
    }
    this.current = index;
    this.currentEntry = this.hits[i];
    this.currentOrdinal = index - place;
    const hit = this.currentEntry;
    if (hit.marks === undefined) {
      // selected once its chunk loads
      this.parts.chunks!.show(hit.chunk);
      this.context.port.reveal(hit.chunk, {
        block: "center",
        inline: "center",
      });
      return;
    }
    hit.marks.forEach((mark) => {
      mark.classList.add("current");
    });
    // A hit inside a folded section, or in a chunk the browser does not lay
    // out, is shown before it is scrolled to.
    for (
      let element = hit.marks[0].parentElement;
      element !== null;
      element = element.parentElement
    ) {
      if (element.nodeName === "DETAILS") {
        (element as HTMLDetailsElement).open = true;
      }
    }
    if (this.parts.chunks !== undefined) {
      this.parts.chunks.show(hit.marks[0]);
    }
    this.context.port.reveal(hit.marks[0], {
      block: "center",
      inline: "center",
    });
  }

  private step(delta: number, next?: string | null) {
    if (
      next !== undefined &&
      next !== null &&
      fold(String(next)).text !== this.keyword
    ) {
      return this.api.search!(next);
    }
    if (this.total === 0) {
      return 0;
    }
    this.select((this.current + delta + this.total) % this.total);
    this.notify();
    return this.total;
  }

  // A search that a new one replaces resolves its `searchDone` with null.
  private reset() {
    this.hits.forEach((hit) => {
      (hit.marks || []).forEach((mark) => {
        const parent = mark.parentNode;
        if (!parent) {
          return;
        }
        while (mark.firstChild) {
          parent.insertBefore(mark.firstChild, mark);
        }
        parent.removeChild(mark);
        parent.normalize();
      });
    });
    this.hits = [];
    this.total = 0;
    this.current = -1;
    this.currentEntry = null;
    this.currentOrdinal = 0;
    this.keyword = "";
    ++this.generation;
    this.complete = true;
    this.resolveDone(null);
  }

  // pagination shows the source flow while marks are in it
  private searchState(active: boolean) {
    this.context.dispatch("odr-search-state", { active });
  }

  start() {
    // `viewport.js` keeps the index text folded, because only a search reads it.
    this.context.parts.fold = foldText;
    this.context.own(() => this.reset());

    // A chunk that loads while a keyword is searched for: its hits move from
    // the index into the DOM, and a hit selected in it is selected there.
    this.context.listen(this.context.root, "odr-chunk-filled", (event) => {
      if (this.keyword === "") {
        return;
      }
      const chunk = event.target as HTMLElement;
      const found = markIn(chunk, this.keyword);
      let at = -1;
      for (let i = 0; i < this.hits.length; ++i) {
        if (this.hits[i].chunk === chunk) {
          at = i;
          break;
        }
      }
      let ordinal = -1;
      if (at !== -1) {
        if (this.currentEntry === this.hits[at]) {
          ordinal = this.currentOrdinal;
          this.currentEntry = null;
        }
        this.hits.splice(at, 1);
      } else if (found.length === 0) {
        return;
      } else {
        // a chunk that loaded before the index counted it
        let high = this.hits.length;
        at = 0;
        while (at < high) {
          const middle = (at + high) >> 1;
          if (precedes(this.hits[middle], { chunk })) {
            at = middle + 1;
          } else {
            high = middle;
          }
        }
      }
      this.hits = this.hits.slice(0, at).concat(found, this.hits.slice(at));
      this.recount();
      if (ordinal !== -1 && this.total > 0) {
        // the DOM states the hits of the chunk; the index only counted them
        const place =
          at < this.hits.length ? this.placeOf(this.hits[at]) : this.total - 1;
        const offset = Math.max(Math.min(ordinal, found.length - 1), 0);
        this.select(Math.min(place + offset, this.total - 1));
      }
      this.notify();
    });

    this.api.resetSearch = () => {
      this.reset();
      this.searchState(false);
      this.notify();
    };

    // Highlights every occurrence, selects the first and returns the count. An
    // occurrence is one hit however many nodes it is written across. The count
    // is what is known at once: the hits of the chunks that have not loaded
    // come with `odr.onSearchChange` and `odr.searchDone`.
    this.api.search = (text) => {
      this.reset();
      this.keyword = fold(
        text === undefined || text === null ? "" : String(text),
      ).text;
      this.searchState(this.keyword !== "");
      if (this.keyword === "") {
        this.notify();
        return 0;
      }
      this.hits = markIn(this.context.root, this.keyword);
      this.total = this.hits.length;
      if (this.total > 0) {
        this.select(0);
      }
      this.complete = false;
      const searched = this.generation;
      const finishing = (pending: PendingChunk[]) => {
        if (searched === this.generation) {
          this.finish(pending);
        }
      };
      if (this.parts.chunks !== undefined) {
        this.parts.chunks.pending(finishing);
      } else {
        finishing([]);
      }
      if (!this.complete) {
        this.notify();
      }
      return this.total;
    };

    // The count of the last search once it holds every chunk, or null where a
    // new search replaced it first.
    this.api.searchDone = () => {
      return new Promise((resolve) => {
        if (this.complete) {
          resolve(this.total);
        } else {
          this.done.push(resolve);
        }
      });
    };

    // An argument is searched for first unless it is already the highlighted
    // keyword, so a host can drive search and step from the same string.
    this.api.searchNext = (text) => {
      return this.step(1, text);
    };

    this.api.searchPrevious = (text) => {
      return this.step(-1, text);
    };
  }
}
