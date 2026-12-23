import { odr } from "../odr.ts";
import type { BlockPiece, PendingChunk, WalkerOptions } from "../odr.ts";

interface MarkedHit {
  marks: HTMLElement[];
  chunk?: undefined;
}

interface CountedHit {
  marks?: undefined;
  chunk: Element;
  count: number;
}

type Hit = MarkedHit | CountedHit;

/// What tells where a hit is.
type HitPlace =
  Pick<MarkedHit, "marks" | "chunk"> | Pick<CountedHit, "marks" | "chunk">;

interface Folded {
  text: string;
  map: number[] | null;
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

const foldedCharacters: Record<string, string> = {};

// Case- and diacritic-folded: one character at a time, so the fold of a
// text is the folds of its characters. Every space folds to one: the page
// holds a tab as is, and a keyword is typed without one.
function foldCharacter(character: string) {
  let folded = foldedCharacters[character];
  if (folded === undefined) {
    folded = foldedCharacters[character] = character
      .normalize("NFD")
      .replace(/[\u0300-\u036f]/g, "")
      .replace(/[\t\n\u00a0\u2000-\u200a\u202f\u205f\u3000]/g, " ")
      .toLowerCase();
  }
  return folded;
}

// A character as `fold` takes it: a surrogate pair is one.
const characters = /[\ud800-\udbff][\udc00-\udfff]|[^\x00-\x7f]/g;

// `fold` with no map, for the text of a chunk: an ASCII character folds by
// `toLowerCase` of the whole text, which is far faster. A `\n` is where the
// text of a block ends, so it stays.
function foldText(text: string) {
  return text
    .replace(characters, foldCharacter)
    .replace(/\t/g, " ")
    .toLowerCase();
}

// `viewport.js` keeps the index text folded, because only a search reads it.
odr.foldSearchText = foldText;

const ascii = /^[\x00-\x7f]*$/;

// The folded `text` plus a folded-index to source-index map (with an end
// sentinel), so a match maps back onto the source string. Folding per
// character is what keeps that map right when a character folds to none or
// to several. ASCII folds one to one, so its map is null, the identity.
function fold(text: string): Folded {
  if (ascii.test(text)) {
    return { text: text.replace(/[\t\n]/g, " ").toLowerCase(), map: null };
  }
  let folded = "";
  const map: number[] = [];
  for (let i = 0; i < text.length; ++i) {
    const unit = text.charCodeAt(i);
    const pair =
      unit >= 0xd800 &&
      unit <= 0xdbff &&
      i + 1 < text.length &&
      text.charCodeAt(i + 1) >= 0xdc00 &&
      text.charCodeAt(i + 1) <= 0xdfff;
    const character = foldCharacter(pair ? text.substr(i, 2) : text[i]);
    for (let j = 0; j < character.length; ++j) {
      map.push(i);
    }
    folded += character;
    if (pair) {
      ++i;
    }
  }
  map.push(text.length);
  return { text: folded, map };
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

const inner = /[\u1160-\u11ff\u3099\u309a]/;

// Where `needle` is in `text` from `from` on, -1 for nowhere. A match that
// ends within a syllable or a voiced kana, which fold to several, is none.
function find(text: string, needle: string, from: number) {
  let at = text.indexOf(needle, from);
  while (at !== -1 && inner.test(text.charAt(at + needle.length))) {
    at = text.indexOf(needle, at + 1);
  }
  return at;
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

// How often `needle` is in `text`, counted as `findIn` counts.
function count(text: string, needle: string) {
  let found = 0;
  for (
    let at = find(text, needle, 0);
    at !== -1;
    at = find(text, needle, at + needle.length)
  ) {
    ++found;
  }
  return found;
}

// Marks every occurrence under `root` and returns the hits in reading order.
function markIn(root: Node) {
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
  const found = markIn(chunk);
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
  hits = markIn(document.body);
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
