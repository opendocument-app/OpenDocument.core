// The pages as the page ops leave them.

import type { Entry, PageChange, Slot } from "./types.ts";

/// `[{page, rotate}]` for a page of @p source, `[{blank, rotate}]` for one
/// that an op of @p entries added, `blank` its id.
export function arranged(source: number[], entries: Entry[]): Slot[] {
  const slots: Slot[] = source.map((page) => ({ page, rotate: 0 }));
  entries.forEach((e) => {
    if (e.type !== "page") {
      return;
    }
    if (e.op === "remove") {
      slots.splice(e.index, 1);
    } else if (e.op === "move") {
      slots.splice(e.to, 0, slots.splice(e.index, 1)[0]);
    } else if (e.op === "rotate") {
      slots[e.index].rotate += e.degrees;
    } else {
      slots.splice(e.index, 0, { blank: e.id, rotate: 0 });
    }
  });
  return slots;
}

/// Whether @p op changes an arrangement of @p count pages. Throws where it
/// names no page of it, or no quarter turn.
export function changes(count: number, op: PageChange): boolean {
  const valid = function (i: unknown, end: number): boolean {
    return typeof i === "number" && i % 1 === 0 && i >= 0 && i < end;
  };
  if (!valid(op.index, op.op === "insert" ? count + 1 : count)) {
    throw new RangeError(`odr.annotation: no page ${op.index}`);
  }
  if (op.op === "move" && !valid(op.to, count)) {
    throw new RangeError(`odr.annotation: no page ${op.to}`);
  }
  if (
    op.op === "rotate" &&
    (typeof op.degrees !== "number" || op.degrees % 90 !== 0)
  ) {
    throw new RangeError("odr.annotation: a page turns by 90 degrees");
  }
  return !(
    (op.op === "move" && op.to === op.index) ||
    (op.op === "rotate" && op.degrees % 360 === 0)
  );
}

/// Whether @p op takes the last page of the document's own.
export function takesLast(slots: Slot[], op: PageChange): boolean {
  return (
    op.op === "remove" &&
    slots[op.index].blank === undefined &&
    slots.filter((slot) => slot.blank === undefined).length === 1
  );
}
