// `odr.search`: finding a keyword, and stepping through its hits.

import { odr } from "../odr.ts";
import type { PendingChunk } from "../odr.ts";
import { count, fold, foldText } from "./fold.ts";
import { markIn } from "./marks.ts";
import type { MarkedHit } from "./marks.ts";

interface CountedHit {
  marks?: undefined;
  chunk: Element;
  count: number;
}

type Hit = MarkedHit | CountedHit;

/// What tells where a hit is.
type HitPlace =
  Pick<MarkedHit, "marks" | "chunk"> | Pick<CountedHit, "marks" | "chunk">;

// The hits in document order: `{marks}` for a hit in the DOM, and
// `{chunk, count}` for the hits of a chunk that has not loaded, which the
// index counted (`lazy-loading.md` decision 4). `total` is the number of
// hits, and `current` the place of the selected one among them, which is
// `currentEntry` and the hit `currentOrdinal` of it.
let hits: Hit[] = [];
let total = 0;
let current = -1;
let currentEntry: Hit | null = null;
let currentOrdinal = 0;
let keyword = "";
let complete = true;
let generation = 0;
let done: ((found: number | null) => void)[] = [];

// `viewport.js` keeps the index text folded, because only a search reads it.
odr.foldSearchText = foldText;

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

// The place of the first hit of `entry` among all hits.
function placeOf(entry: Hit) {
  let place = 0;
  for (let i = 0; i < hits.length && hits[i] !== entry; ++i) {
    place += weight(hits[i]);
  }
  return place;
}

// `total` and `current` again, after `hits` changed around the selected
// entry, which stays selected.
function recount() {
  total = 0;
  for (let i = 0; i < hits.length; ++i) {
    total += weight(hits[i]);
  }
  current = currentEntry === null ? -1 : placeOf(currentEntry) + currentOrdinal;
}

function resolveDone(found: number | null) {
  const waiting = done;
  done = [];
  waiting.forEach((resolve) => {
    resolve(found);
  });
}

function notify() {
  if (typeof odr.onSearchChange === "function") {
    odr.onSearchChange({
      count: total,
      current,
      complete,
    });
  }
  if (complete) {
    resolveDone(total);
  }
}

// Adds the hits that the text of the chunks that have not loaded holds.
// Both lists are in document order, so they merge.
function finish(pending: PendingChunk[]) {
  const counted: CountedHit[] = [];
  pending.forEach((chunk) => {
    if (chunk.text === null) {
      return;
    }
    const text = chunk.folded ? chunk.text : foldText(chunk.text);
    const found = count(text, keyword);
    if (found > 0) {
      counted.push({ chunk: chunk.chunk, count: found });
    }
  });
  const merged: Hit[] = [];
  let i = 0;
  let j = 0;
  while (i < hits.length || j < counted.length) {
    const fromHits =
      j === counted.length ||
      (i < hits.length && precedes(hits[i], counted[j]));
    merged.push(fromHits ? hits[i++] : counted[j++]);
  }
  hits = merged;
  complete = true;
  recount();
  if (currentEntry === null && total > 0) {
    select(0);
  }
  notify();
}

// A chunk that loads while a keyword is searched for: its hits move from
// the index into the DOM, and a hit selected in it is selected there.
document.addEventListener("odr-chunk-filled", (event) => {
  if (keyword === "") {
    return;
  }
  const chunk = event.target as HTMLElement;
  const found = markIn(chunk, keyword);
  let at = -1;
  for (let i = 0; i < hits.length; ++i) {
    if (hits[i].chunk === chunk) {
      at = i;
      break;
    }
  }
  let ordinal = -1;
  if (at !== -1) {
    if (currentEntry === hits[at]) {
      ordinal = currentOrdinal;
      currentEntry = null;
    }
    hits.splice(at, 1);
  } else if (found.length === 0) {
    return;
  } else {
    // a chunk that loaded before the index counted it
    let high = hits.length;
    at = 0;
    while (at < high) {
      const middle = (at + high) >> 1;
      if (precedes(hits[middle], { chunk })) {
        at = middle + 1;
      } else {
        high = middle;
      }
    }
  }
  hits = hits.slice(0, at).concat(found, hits.slice(at));
  recount();
  if (ordinal !== -1 && total > 0) {
    // the DOM states the hits of the chunk; the index only counted them
    const place = at < hits.length ? placeOf(hits[at]) : total - 1;
    const offset = Math.max(Math.min(ordinal, found.length - 1), 0);
    select(Math.min(place + offset, total - 1));
  }
  notify();
});

function select(index: number) {
  if (currentEntry !== null && currentEntry.marks !== undefined) {
    currentEntry.marks.forEach((mark) => {
      mark.classList.remove("current");
    });
  }
  let place = 0;
  let i = 0;
  while (place + weight(hits[i]) <= index) {
    place += weight(hits[i++]);
  }
  current = index;
  currentEntry = hits[i];
  currentOrdinal = index - place;
  const hit = currentEntry;
  if (hit.marks === undefined) {
    // selected once its chunk loads
    odr.chunks.show(hit.chunk);
    hit.chunk.scrollIntoView({ block: "center", inline: "center" });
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
  if (odr.chunks !== undefined) {
    odr.chunks.show(hit.marks[0]);
  }
  hit.marks[0].scrollIntoView({ block: "center", inline: "center" });
}

function step(delta: number, next?: string | null) {
  if (
    next !== undefined &&
    next !== null &&
    fold(String(next)).text !== keyword
  ) {
    return odr.search!(next);
  }
  if (total === 0) {
    return 0;
  }
  select((current + delta + total) % total);
  notify();
  return total;
}

// A search that a new one replaces resolves its `searchDone` with null.
function reset() {
  hits.forEach((hit) => {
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
  hits = [];
  total = 0;
  current = -1;
  currentEntry = null;
  currentOrdinal = 0;
  keyword = "";
  ++generation;
  complete = true;
  resolveDone(null);
}

// pagination shows the source flow while marks are in it
function searchState(active: boolean) {
  document.dispatchEvent(
    new CustomEvent("odr-search-state", { detail: { active } }),
  );
}

odr.resetSearch = function () {
  reset();
  searchState(false);
  notify();
};

// Highlights every occurrence, selects the first and returns the count. An
// occurrence is one hit however many nodes it is written across. The count
// is what is known at once: the hits of the chunks that have not loaded
// come with `odr.onSearchChange` and `odr.searchDone`.
odr.search = function (text) {
  reset();
  keyword = fold(text === undefined || text === null ? "" : String(text)).text;
  searchState(keyword !== "");
  if (keyword === "") {
    notify();
    return 0;
  }
  hits = markIn(document.body, keyword);
  total = hits.length;
  if (total > 0) {
    select(0);
  }
  complete = false;
  const searched = generation;
  const finishing = function (pending: PendingChunk[]) {
    if (searched === generation) {
      finish(pending);
    }
  };
  if (odr.chunks !== undefined && typeof odr.chunks.pending === "function") {
    odr.chunks.pending(finishing);
  } else {
    finishing([]);
  }
  if (!complete) {
    notify();
  }
  return total;
};

// The count of the last search once it holds every chunk, or null where a
// new search replaced it first.
odr.searchDone = function () {
  return new Promise((resolve) => {
    if (complete) {
      resolve(total);
    } else {
      done.push(resolve);
    }
  });
};

// An argument is searched for first unless it is already the highlighted
// keyword, so a host can drive search and step from the same string.
odr.searchNext = function (text) {
  return step(1, text);
};

odr.searchPrevious = function (text) {
  return step(-1, text);
};
