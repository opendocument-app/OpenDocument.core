// The pen and the eraser, for the editor whose `strokes` says where lines go
// (`docs/design/object-editing.md` decision 6):
// - `offered(scope)`: whether this page has a use for the tools
// - `ready(detail)`: whether one can be armed now, refusing where not
// - `layerAt(event)`: the element a press at @p event draws in, or the one
//   whose lines the eraser takes; null where the page keeps the press
// - `insert(layer, stroke)` and `erase(frames)`: one undo step each

import type { Stroke } from "../odr.ts";
import type { DrawingTool, PenStyle } from "../../page-api";
import {
  layerPoint,
  linesIn,
  strokeFrame,
  strokePath,
  touches,
} from "./strokes.ts";
import type { ErasableLine, ScreenPoint } from "./strokes.ts";
import { Part } from "../lifecycle.ts";
import { pixels } from "../document-editor/values.ts";
import type { EditingMode } from "./editing.ts";

interface PenDrawing extends Stroke {
  pointer: number;
  layer: HTMLElement;
  frame: HTMLElement;
  path: SVGPathElement;
}

interface EraserPass {
  pointer: number;
  layer: HTMLElement;
  points?: undefined;
  at: ScreenPoint;
  lines: ErasableLine[];
  taken: HTMLElement[];
}

/// Hides every stroke between the eraser's last place and @p event; the
/// release takes them.
function eraseTo(pass: EraserPass, event: PointerEvent) {
  const from = pass.at;
  const to = { x: event.clientX, y: event.clientY };
  pass.at = to;
  pass.lines = pass.lines.filter((line) => {
    const touched = touches(line.points, from, to);
    if (touched) {
      line.frame.style.visibility = "hidden";
      pass.taken.push(line.frame);
    }
    return !touched;
  });
}

function drawTo(line: PenDrawing, event: PointerEvent) {
  const samples =
    typeof event.getCoalescedEvents === "function"
      ? event.getCoalescedEvents()
      : [];
  (samples.length === 0 ? [event] : samples).forEach((sample) => {
    const point = layerPoint(line.layer, sample);
    const last = line.points.slice(-2);
    // a pointer jitters while nearly still
    if (Math.abs(point[0] - last[0]) + Math.abs(point[1] - last[1]) >= 0.5) {
      line.points.push(point[0], point[1]);
    }
  });
  line.path.setAttribute("d", strokePath(line.points));
}

/// Whether the core writes a line of @p width: 1 to 20116800 EMUs, the most a
/// line of a docx, pptx or xlsx can be.
export function isPenWidth(width: string) {
  const emus = Math.round(pixels(width, 0) * 9525);
  return (
    /^(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/.test(width) &&
    emus >= 1 &&
    emus <= 20116800
  );
}

export class Pen extends Part<EditingMode> {
  // "pen", "eraser" or null, and what the pen draws with
  private tool: DrawingTool | null = null;
  private pen: PenStyle = { color: "#1a73e8", width: "2pt" };

  // the pointer drawing or erasing:
  // `{pointer, layer, points, color, width, frame, path}` or
  // `{pointer, layer, at, lines, taken}`
  private drawing: PenDrawing | EraserPass | null = null;

  strokes() {
    for (let i = this.owner.editors.all.length - 1; i >= 0; --i) {
      if (this.owner.editors.all[i].strokes !== undefined) {
        return this.owner.editors.all[i].strokes!;
      }
    }
    return null;
  }

  setTool(next: DrawingTool | null) {
    if (![null, "pen", "eraser"].includes(next)) {
      throw new Error(`odr.editing: no tool ${next}`);
    }
    if (next !== null) {
      if (this.strokes() === null) {
        this.owner.host.refuse("unsupportedEdit", { tool: next });
        return false;
      }
      if (!this.strokes()!.ready({ tool: next })) {
        return false;
      }
      this.context.deselect();
    }
    this.dropDrawing();
    const changed = next !== this.tool;
    this.tool = next;
    this.context.root.classList.toggle("odr-drawing", this.tool !== null);
    if (changed) {
      this.owner.host.fire("onDrawingToolChange", { tool: next });
    }
    return true;
  }

  /// Ends the line or the pass under way as if it had not begun.
  private dropDrawing() {
    if (this.drawing === null) {
      return;
    }
    if (this.drawing.points === undefined) {
      this.drawing.taken.forEach((frame) => {
        frame.style.visibility = "";
      });
    } else {
      this.drawing.frame.remove();
    }
    this.drawing = null;
  }

  private moveTo(event: PointerEvent) {
    if (this.drawing!.points === undefined) {
      eraseTo(this.drawing as EraserPass, event);
    } else {
      drawTo(this.drawing as PenDrawing, event);
    }
  }

  /// The layer a press at @p event draws in, null where the page keeps it.
  private pressedLayer(event: MouseEvent) {
    return this.tool !== null &&
      event.target instanceof Element &&
      this.context.reaches(event.target)
      ? this.strokes()!.layerAt(event)
      : null;
  }

  readonly getTool = () => this.tool;

  /// Has the pen draw with @p style, one left out staying. False, and nothing
  /// changed, where it is no colour or no width.
  readonly setPen = (style: Partial<PenStyle>) => {
    const next = { ...this.pen, ...style };
    if (!/^#[0-9a-f]{6}$/i.test(next.color) || !isPenWidth(next.width)) {
      return false;
    }
    this.pen = { color: next.color, width: next.width };
    return true;
  };

  start() {
    // ahead of the listeners that place a caret, pin a cell or drag a frame
    this.context.listen(
      document,
      "pointerdown",
      (event) => {
        const layer = this.pressedLayer(event);
        if (layer === null) {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        if (event.button !== 0 || this.drawing !== null) {
          return;
        }
        try {
          layer.setPointerCapture(event.pointerId);
        } catch {
          // a pointer the browser did not report, as a script dispatches one
        }
        if (this.tool === "eraser") {
          this.drawing = {
            pointer: event.pointerId,
            layer,
            at: { x: event.clientX, y: event.clientY },
            lines: linesIn(layer),
            taken: [],
          };
          eraseTo(this.drawing, event);
          return;
        }
        const points = layerPoint(layer, event);
        const frame = strokeFrame({
          points,
          color: this.pen.color,
          width: this.pen.width,
        });
        layer.appendChild(frame);
        this.drawing = {
          pointer: event.pointerId,
          layer,
          points,
          color: this.pen.color,
          width: this.pen.width,
          frame,
          path: frame.querySelector("path")!,
        };
      },
      true,
    );

    // the press would else place a caret, open a cell or follow a link
    (["mousedown", "click", "dblclick"] as const).forEach((type) => {
      this.context.listen(
        document,
        type,
        (event) => {
          if (this.pressedLayer(event) !== null) {
            event.preventDefault();
            event.stopPropagation();
          }
        },
        true,
      );
    });

    this.context.listen(document, "pointermove", (event) => {
      if (event.pointerId === this.drawing?.pointer) {
        this.moveTo(event);
      }
    });

    this.context.listen(document, "pointerup", (event) => {
      if (event.pointerId !== this.drawing?.pointer) {
        return;
      }
      this.moveTo(event);
      const ended = this.drawing;
      this.dropDrawing();
      if (ended.points !== undefined) {
        this.strokes()!.insert(ended.layer, {
          points: ended.points,
          color: ended.color,
          width: ended.width,
        });
        return;
      }
      // another participant may have taken one meanwhile
      const taken = ended.taken.filter((frame) => frame.isConnected);
      if (taken.length > 0) {
        this.strokes()!.erase(taken);
      }
    });

    this.context.listen(document, "pointercancel", (event) => {
      if (event.pointerId === this.drawing?.pointer) {
        this.dropDrawing();
      }
    });
  }
}
