// The lines of the pen on a sheet: drawing and erasing them, as the page's
// own steps and as another participant's.

import type { ElementId } from "../../page-api";
import type { Op, Stroke, Strokes } from "../odr.ts";
import { isIndex } from "./editors.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

/// A drawn line that was taken, and where it stood.
interface ErasedStroke {
  frame: HTMLElement;
  layer: HTMLElement;
  next: Node | null;
}

/// The id @p frame states: a number the render wrote, else a created id.
function strokeId(frame: Element): ElementId {
  const id = frame.getAttribute("data-odr-id")!;
  return /^[0-9]+$/.test(id) ? Number(id) : id;
}

function putBack(taken: ErasedStroke) {
  const next = taken.next;
  taken.layer.insertBefore(
    taken.frame,
    next !== null && next.parentNode === taken.layer ? next : null,
  );
}

function layerOf(table: Element) {
  return table.querySelector<HTMLElement>(".odr-sheet-shapes");
}

export class SheetStrokes extends Part<SheetEditing> {
  /// where each erased line sat, by its id, for a restore another participant
  /// sends
  private readonly erased = new Map<ElementId, ErasedStroke>();
  private lastMinted = 0;

  readonly calls: Strokes = {
    offered: () => {
      return (
        this.api.editing.scope() !== "paragraph" &&
        this.context.root.getAttribute("data-odr-inserts") === null
      );
    },
    ready: (detail) => {
      if (!this.api.editing.isEnabled()) {
        return false;
      }
      const reason = !this.api.editing.isEditable()
        ? "readOnly"
        : this.api.editing.scope() === "paragraph"
          ? "outOfScope"
          : !this.calls.offered()
            ? "unsupportedEdit"
            : null;
      if (reason !== null) {
        this.api.editing.refuse(reason, detail);
        return false;
      }
      this.owner.editors.onEach("finish")();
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
    insert: (layer, stroke) => {
      this.insertStroke(
        layer,
        stroke,
        `${this.owner.history.client}:${++this.lastMinted}`,
      );
    },
    erase: (frames) => this.eraseStrokes(frames),
  };

  /// Runs @p apply as the step on @p table that @p ops are.
  private strokeStep(
    table: HTMLElement,
    ops: Op[],
    apply: () => void,
    revert: () => void,
  ) {
    apply();
    this.owner.history.record({
      sheet: this.owner.editors.ofTable.get(table)!.index(),
      table,
      replay: (move) => {
        move();
        this.api.editing.changed();
      },
      ops,
      undo: revert,
      redo: apply,
    });
    this.api.editing.changed();
  }

  /// Draws @p stroke in @p layer as the element @p id.
  private insertStroke(layer: HTMLElement, stroke: Stroke, id: string) {
    const table = layer.closest<HTMLElement>(".odr-sheet")!;
    const frame = this.api.editing.strokeFrame(stroke);
    frame.setAttribute("data-odr-id", id);
    this.strokeStep(
      table,
      [
        {
          op: "insertStroke",
          id,
          sheet: this.owner.editors.ofTable.get(table)!.index(),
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

  /// Takes @p frames, lines of one sheet, as one step.
  private readonly eraseStrokes = (frames: HTMLElement[]) => {
    const layer = frames[0].parentNode as HTMLElement;
    const taken = frames.map((frame): ErasedStroke => ({
      frame,
      layer,
      next: null,
    }));
    this.strokeStep(
      layer.closest<HTMLElement>(".odr-sheet")!,
      frames.map((frame) => ({ op: "removeElement", id: strokeId(frame) })),
      () => {
        taken.forEach((one) => {
          one.next = one.frame.nextSibling;
          this.erased.set(strokeId(one.frame), one);
          one.frame.remove();
        });
      },
      () => {
        // backwards, as each `next` is what stood there as it went
        taken.slice().reverse().forEach(putBack);
      },
    );
  };

  /// Applies another participant's @p op on a drawn line; false where it
  /// cannot.
  applyStrokeOp(op: Op) {
    if (op.op === "insertStroke") {
      if (!isIndex(op.sheet, this.owner.editors.all.length)) {
        return false;
      }
      this.insertStroke(
        layerOf(this.owner.editors.all[op.sheet].sheet.table)!,
        op as Op & Stroke,
        op.id,
      );
      return true;
    }
    if (op.op === "restoreElement") {
      const taken = this.erased.get(op.id);
      if (taken === undefined || taken.frame.isConnected) {
        return false;
      }
      this.strokeStep(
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
      this.context.findAll<HTMLElement>(
        ".odr-sheet-shapes > .odr-stroke[data-odr-id]",
      ),
    ).find((one) => strokeId(one) === op.id);
    if (frame === undefined) {
      return false;
    }
    this.eraseStrokes([frame]);
    return true;
  }
}
