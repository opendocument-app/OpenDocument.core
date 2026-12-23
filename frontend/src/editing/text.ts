// What the editors of text share: what was typed, and what changed.

import type { TextDifference } from "../odr.ts";

/// The text an input event puts in. In an editable element WebKit hands a
/// picked suggestion or autocorrection over in `dataTransfer`, with
/// `data` null.
export function insertedText(event: InputEvent) {
  if (event.data !== null) {
    return event.data;
  }
  return event.dataTransfer ? event.dataTransfer.getData("text/plain") : "";
}

/// What turns @p before into @p after: `inserted` takes the place of
/// `deleted` at `offset`, in UTF-16 code units.
export function textDifference(before: string, after: string): TextDifference {
  let start = 0;
  const limit = Math.min(before.length, after.length);
  while (start < limit && before[start] === after[start]) {
    ++start;
  }
  let end = 0;
  while (
    end < limit - start &&
    before[before.length - 1 - end] === after[after.length - 1 - end]
  ) {
    ++end;
  }
  // core refuses an offset inside a surrogate pair
  if (start > 0 && /[\uDC00-\uDFFF]/.test(before[start])) {
    --start;
  }
  if (end > 0 && /[\uD800-\uDBFF]/.test(before[before.length - end - 1])) {
    --end;
  }
  return {
    offset: start,
    deleted: before.slice(start, before.length - end),
    inserted: after.slice(start, after.length - end),
  };
}

/// Adjacent code-point boundary for a fallback delete, in UTF-16 offsets.
export function characterOffset(
  text: string,
  offset: number,
  direction: number,
) {
  let next = Math.max(0, Math.min(text.length, offset + direction));
  const before = text.charCodeAt(next - 1);
  const after = text.charCodeAt(next);
  if (
    before >= 0xd800 &&
    before <= 0xdbff &&
    after >= 0xdc00 &&
    after <= 0xdfff
  ) {
    next += direction;
  }
  return next;
}
