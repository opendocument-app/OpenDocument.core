// The lines of the pen on a sheet: drawing and erasing them, as the page's
// own steps and as another participant's.

import type { ElementId } from "../../page-api";
import { odr } from "../odr.ts";
import type { Op, Stroke, Strokes } from "../odr.ts";
import { editorOfTable, editors, isIndex, onEach } from "./editors.ts";
import { record, shared } from "./shared.ts";

/// A drawn line that was taken, and where it stood.
interface ErasedStroke {
  frame: HTMLElement;
  layer: HTMLElement;
  next: Node | null;
}

/// where each erased line sat, by its id, for a restore another participant
/// sends
const erased = new Map<ElementId, ErasedStroke>();
let lastMinted = 0;

/// Runs @p apply as the step on @p table that @p ops are.
function strokeStep(
  table: HTMLElement,
  ops: Op[],
  apply: () => void,
  revert: () => void,
) {
  apply();
  record({
    sheet: editorOfTable.get(table)!.index(),
    table,
    replay(move) {
      move();
      odr.editing.changed();
    },
    ops,
    undo: revert,
    redo: apply,
  });
  odr.editing.changed();
}

/// Draws @p stroke in @p layer as the element @p id.
function insertStroke(layer: HTMLElement, stroke: Stroke, id: string) {
  const table = layer.closest<HTMLElement>(".odr-sheet")!;
  const frame = odr.editing.strokeFrame(stroke);
  frame.setAttribute("data-odr-id", id);
  strokeStep(
    table,
    [
      {
        op: "insertStroke",
        id,
        sheet: editorOfTable.get(table)!.index(),
        points: stroke.points,
        color: stroke.color,
        width: stroke.width,
      },
    ],
    () => {
      layer.appendChild(frame);
    },
    () => {
      frame.remove();
    },
  );
}

/// The id @p frame states: a number the render wrote, else a created id.
function strokeId(frame: Element): ElementId {
  const id = frame.getAttribute("data-odr-id")!;
  return /^[0-9]+$/.test(id) ? Number(id) : id;
}

/// Takes @p frames, lines of one sheet, as one step.
function eraseStrokes(frames: HTMLElement[]) {
  const layer = frames[0].parentNode as HTMLElement;
  const taken = frames.map((frame): ErasedStroke => ({
    frame,
    layer,
    next: null,
  }));
  strokeStep(
    layer.closest<HTMLElement>(".odr-sheet")!,
    frames.map((frame) => ({ op: "removeElement", id: strokeId(frame) })),
    () => {
      taken.forEach((one) => {
        one.next = one.frame.nextSibling;
        erased.set(strokeId(one.frame), one);
        one.frame.remove();
      });
    },
    () => {
      // backwards, as each `next` is what stood there as it went
      taken.slice().reverse().forEach(putBack);
    },
  );
}

function putBack(taken: ErasedStroke) {
  const next = taken.next;
  taken.layer.insertBefore(
    taken.frame,
    next !== null && next.parentNode === taken.layer ? next : null,
  );
}

/// Applies another participant's @p op on a drawn line; false where it
/// cannot.
export function applyStrokeOp(op: Op) {
  if (op.op === "insertStroke") {
    if (!isIndex(op.sheet, editors.length)) {
      return false;
    }
    insertStroke(
      layerOf(editors[op.sheet].sheet.table)!,
      op as Op & Stroke,
      op.id,
    );
    return true;
  }
  if (op.op === "restoreElement") {
    const taken = erased.get(op.id);
    if (taken === undefined || taken.frame.isConnected) {
      return false;
    }
    strokeStep(
      taken.layer.closest<HTMLElement>(".odr-sheet")!,
      [op],
      () => {
        putBack(taken);
      },
      () => {
        taken.frame.remove();
      },
    );
    return true;
  }
  const frame = Array.from(
    document.querySelectorAll<HTMLElement>(
      ".odr-sheet-shapes > .odr-stroke[data-odr-id]",
    ),
  ).find((one) => strokeId(one) === op.id);
  if (frame === undefined) {
    return false;
  }
  eraseStrokes([frame]);
  return true;
}

function layerOf(table: Element) {
  return table.querySelector<HTMLElement>(".odr-sheet-shapes");
}

export const strokes: Strokes = {
  offered() {
    return (
      odr.editing.scope() !== "paragraph" &&
      document.body.getAttribute("data-odr-inserts") === null
    );
  },
  ready(detail) {
    if (!odr.editing.isEnabled()) {
      return false;
    }
    const reason = !odr.editing.isEditable()
      ? "readOnly"
      : odr.editing.scope() === "paragraph"
        ? "outOfScope"
        : !strokes.offered()
          ? "unsupportedEdit"
          : null;
    if (reason !== null) {
      odr.editing.refuse(reason, detail);
      return false;
    }
    onEach("finish")();
    return true;
  },
  layerAt(event) {
    const table = (event.target as Element).closest(".odr-sheet");
    return table === null ||
      (event.target as Element).closest(
        ".odr-sheet-head,.odr-sheet-row-header," +
          ".odr-sheet-grid-ruler,.odr-sheet-grid-gutter",
      ) !== null
      ? null
      : layerOf(table);
  },
  insert(layer, stroke) {
    insertStroke(layer, stroke, `${shared.client}:${++lastMinted}`);
  },
  erase: eraseStrokes,
};
