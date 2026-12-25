// The pages as the page ops leave them.

import { moved } from "../several.ts";
import type { Entry, PageChange, Slot } from "./types.ts";

/// `{page, rotate}` for a page of @p source, with `source` for one of another
/// pdf, and `{blank, rotate}` for one that an op of @p entries added, `blank`
/// its id.
export function arranged(source: number[], entries: Entry[]): Slot[] {
  let slots: Slot[] = source.map((page) => ({ page, rotate: 0 }));
  entries.forEach((e) => {
    if (e.type !== "page") {
      return;
    }
    if (e.op === "remove") {
      slots = slots.filter((_, i) => !e.pages.includes(i));
    } else if (e.op === "move") {
      slots = moved(slots, e.pages, e.to);
    } else if (e.op === "rotate") {
      e.pages.forEach((i) => {
        slots[i].rotate += e.degrees;
      });
    } else if (e.op === "copy") {
      const copies = e.pages.map((i, n) =>
        slots[i].blank === undefined
          ? { ...slots[i] }
          : { ...slots[i], blank: `${e.id}.${n}` },
      );
      slots.splice(e.to, 0, ...copies);
    } else if (e.from) {
      slots.splice(e.index, 0, ...e.from.map((p) => ({ ...p, rotate: 0 })));
    } else {
      slots.splice(e.index, 0, { blank: e.id, rotate: 0 });
    }
  });
  return slots;
}

/// Whether @p op changes an arrangement of @p count pages. Throws where it
/// names no page of it, or no quarter turn.
export function changes(count: number, op: PageChange): boolean {
  const valid = (i: unknown, end: number): boolean =>
    typeof i === "number" && i % 1 === 0 && i >= 0 && i < end;
  const insert = op.op === "insert";
  const pages = insert ? [op.index] : op.pages;
  pages.forEach((page) => {
    if (!valid(page, insert ? count + 1 : count)) {
      throw new RangeError(`odr.annotation: no page ${page}`);
    }
  });
  const places =
    op.op === "move" ? count - pages.length : op.op === "copy" ? count : null;
  if (places !== null && !valid((op as { to: number }).to, places + 1)) {
    throw new RangeError(
      `odr.annotation: no place ${(op as { to: number }).to} for the pages`,
    );
  }
  if (
    op.op === "rotate" &&
    (typeof op.degrees !== "number" || op.degrees % 90 !== 0)
  ) {
    throw new RangeError("odr.annotation: a page turns by 90 degrees");
  }
  return !(
    pages.length === 0 ||
    (insert && op.from?.length === 0) ||
    (op.op === "move" && pages.every((page, i) => page === op.to + i)) ||
    (op.op === "rotate" && op.degrees % 360 === 0)
  );
}

/// Whether @p slot is a page of the document's own.
export function isOwn(slot: Slot): boolean {
  return slot.blank === undefined && slot.source === undefined;
}

/// Whether @p op leaves no page of the document's own.
export function takesLast(slots: Slot[], op: PageChange): boolean {
  return (
    op.op === "remove" &&
    op.pages.some((i) => isOwn(slots[i])) &&
    slots.every((slot, i) => !isOwn(slot) || op.pages.includes(i))
  );
}
