// `odr.search`: finding a keyword, and stepping through its hits.

import type { PendingChunk } from "../odr.ts";
import { count, fold, foldWithMap } from "./fold.ts";
import { Hits, nodeOf } from "./hits.ts";
import type { CountedHit } from "./hits.ts";
import { markIn } from "./marks.ts";
import { Installed } from "../lifecycle.ts";

export class Search extends Installed {
  private hits = new Hits();
  private keyword = "";
  private complete = true;
  private generation = 0;
  private done: ((found: number | null) => void)[] = [];

  private resolveDone(found: number | null) {
    const waiting = this.done;
    this.done = [];
    waiting.forEach((resolve) => {
      resolve(found);
    });
  }

  private notify() {
    this.context.emit("onSearchChange", {
      count: this.hits.total,
      current: this.hits.current,
      complete: this.complete,
    });
    if (this.complete) {
      this.resolveDone(this.hits.total);
    }
  }

  // Adds the hits that the text of the chunks that have not loaded holds.
  private finish(pending: PendingChunk[]) {
    const counted: CountedHit[] = [];
    pending.forEach((chunk) => {
      if (chunk.text === null) {
        return;
      }
      const text = chunk.folded ? chunk.text : fold(chunk.text);
      const found = count(text, this.keyword);
      if (found > 0) {
        counted.push({ chunk: chunk.chunk, count: found });
      }
    });
    this.hits.merge(counted);
    this.complete = true;
    if (this.hits.selected === null && this.hits.total > 0) {
      this.select(0);
    }
    this.notify();
  }

  private select(place: number) {
    this.hits.selected?.marks?.forEach((mark) => {
      mark.classList.remove("current");
    });
    this.hits.select(place);
    this.show();
  }

  // Shows the selected hit, or the chunk it is in, where it shows once that
  // loads. A folded section around it opens, and a chunk the browser does not
  // lay out is laid out before it is scrolled to.
  private show() {
    const hit = this.hits.selected;
    if (hit === null) {
      return;
    }
    hit.marks?.forEach((mark) => {
      mark.classList.add("current");
    });
    const node = nodeOf(hit);
    for (
      let element = node.parentElement;
      element !== null;
      element = element.parentElement
    ) {
      if (element.nodeName === "DETAILS") {
        (element as HTMLDetailsElement).open = true;
      }
    }
    this.parts.chunks?.show(node);
    this.context.port.reveal(node, { block: "center", inline: "center" });
  }

  private step(delta: number, next?: string | null) {
    if (
      next !== undefined &&
      next !== null &&
      foldWithMap(String(next)).text !== this.keyword
    ) {
      return this.api.search!(next);
    }
    const total = this.hits.total;
    if (total === 0) {
      return 0;
    }
    this.select((this.hits.current + delta + total) % total);
    this.notify();
    return total;
  }

  // A search that a new one replaces resolves its `searchDone` with null.
  private reset() {
    this.hits.entries.forEach((hit) => {
      hit.marks?.forEach((mark) => {
        const parent = mark.parentNode;
        if (parent) {
          mark.replaceWith(...Array.from(mark.childNodes));
          parent.normalize();
        }
      });
    });
    this.hits = new Hits();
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
    this.context.parts.fold = fold;
    this.context.own(() => this.reset());

    // A chunk that loads while a keyword is searched for: its hits move from
    // the index into the DOM, and a hit selected in it is selected there.
    this.context.listen(this.context.root, "odr-chunk-filled", (event) => {
      if (this.keyword === "") {
        return;
      }
      const chunk = event.target as HTMLElement;
      const selected = this.hits.selected;
      if (!this.hits.replace(chunk, markIn(chunk, this.keyword))) {
        return;
      }
      if (this.hits.selected !== selected) {
        this.show();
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
      this.keyword = foldWithMap(
        text === undefined || text === null ? "" : String(text),
      ).text;
      this.searchState(this.keyword !== "");
      if (this.keyword === "") {
        this.notify();
        return 0;
      }
      this.hits = new Hits(markIn(this.context.root, this.keyword));
      if (this.hits.total > 0) {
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
      return this.hits.total;
    };

    // The count of the last search once it holds every chunk, or null where a
    // new search replaced it first.
    this.api.searchDone = () =>
      new Promise((resolve) => {
        if (this.complete) {
          resolve(this.hits.total);
        } else {
          this.done.push(resolve);
        }
      });

    // An argument is searched for first unless it is already the highlighted
    // keyword, so a host can drive search and step from the same string.
    this.api.searchNext = (text) => this.step(1, text);

    this.api.searchPrevious = (text) => this.step(-1, text);
  }
}
