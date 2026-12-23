// Folding text for the search, and finding a keyword in folded text.

interface Folded {
  text: string;
  map: number[] | null;
}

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
export function foldText(text: string) {
  return text
    .replace(characters, foldCharacter)
    .replace(/\t/g, " ")
    .toLowerCase();
}

const ascii = /^[\x00-\x7f]*$/;

// The folded `text` plus a folded-index to source-index map (with an end
// sentinel), so a match maps back onto the source string. Folding per
// character is what keeps that map right when a character folds to none or
// to several. ASCII folds one to one, so its map is null, the identity.
export function fold(text: string): Folded {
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

const inner = /[\u1160-\u11ff\u3099\u309a]/;

// Where `needle` is in `text` from `from` on, -1 for nowhere. A match that
// ends within a syllable or a voiced kana, which fold to several, is none.
export function find(text: string, needle: string, from: number) {
  let at = text.indexOf(needle, from);
  while (at !== -1 && inner.test(text.charAt(at + needle.length))) {
    at = text.indexOf(needle, at + 1);
  }
  return at;
}

// How often `needle` is in `text`, counted as `findIn` counts.
export function count(text: string, needle: string) {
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
