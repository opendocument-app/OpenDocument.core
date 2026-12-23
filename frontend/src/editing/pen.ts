// The pen and the eraser, for the editor whose `strokes` says where lines go
// (`docs/design/object-editing.md` decision 6):
// - `offered()`: whether this page has a use for the tools
// - `ready(detail)`: whether one can be armed now, refusing where not
// - `layerAt(event)`: the element a press at @p event draws in, or the one
//   whose lines the eraser takes; null where the page keeps the press
// - `insert(layer, stroke)` and `erase(frames)`: one undo step each

import type { Stroke } from "../odr.ts";
import type { DrawingTool, PenStyle } from "../../page-api";
import { editors } from "./editors.ts";
import { refuse } from "./host.ts";
import {
  layerPoint,
  linesIn,
  strokeFrame,
  strokePath,
  touches,
} from "./strokes.ts";
import type { ErasableLine, ScreenPoint } from "./strokes.ts";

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

// "pen", "eraser" or null, and what the pen draws with
let tool: DrawingTool | null = null;
let pen: PenStyle = { color: "#1a73e8", width: "2pt" };

// the pointer drawing or erasing:
// `{pointer, layer, points, color, width, frame, path}` or
// `{pointer, layer, at, lines, taken}`
let drawing: PenDrawing | EraserPass | null = null;

export function strokes() {
  for (let i = editors.length - 1; i >= 0; --i) {
    if (editors[i].strokes !== undefined) {
      return editors[i].strokes!;
    }
  }
  return null;
}

export function setTool(next: DrawingTool | null) {
  if ([null, "pen", "eraser"].indexOf(next) === -1) {
    throw new Error(`odr.editing: no tool ${next}`);
  }
  if (next !== null) {
    if (strokes() === null) {
      refuse("unsupportedEdit", { tool: next });
      return false;
    }
    if (!strokes()!.ready({ tool: next })) {
      return false;
    }
    window.getSelection()!.removeAllRanges();
  }
  dropDrawing();
  tool = next;
  document.documentElement.classList.toggle("odr-drawing", tool !== null);
  return true;
}

/// Ends the line or the pass under way as if it had not begun.
function dropDrawing() {
  if (drawing === null) {
    return;
  }
  if (drawing.points === undefined) {
    drawing.taken.forEach((frame) => {
      frame.style.visibility = "";
    });
  } else {
    drawing.frame.remove();
  }
  drawing = null;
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

function moveTo(event: PointerEvent) {
  if (drawing!.points === undefined) {
    eraseTo(drawing as EraserPass, event);
  } else {
    drawTo(drawing as PenDrawing, event);
  }
}

/// The layer a press at @p event draws in, null where the page keeps it.
function pressedLayer(event: MouseEvent) {
  return tool !== null && event.target instanceof Element
    ? strokes()!.layerAt(event)
    : null;
}

// ahead of the listeners that place a caret, pin a cell or drag a frame
document.addEventListener(
  "pointerdown",
  (event) => {
    const layer = pressedLayer(event);
    if (layer === null) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    if (event.button !== 0 || drawing !== null) {
      return;
    }
    try {
      layer.setPointerCapture(event.pointerId);
    } catch (error) {
      // a pointer the browser did not report, as a script dispatches one
    }
    if (tool === "eraser") {
      drawing = {
        pointer: event.pointerId,
        layer,
        at: { x: event.clientX, y: event.clientY },
        lines: linesIn(layer),
        taken: [],
      };
      eraseTo(drawing, event);
      return;
    }
    const points = layerPoint(layer, event);
    const frame = strokeFrame({
      points,
      color: pen.color,
      width: pen.width,
    });
    layer.appendChild(frame);
    drawing = {
      pointer: event.pointerId,
      layer,
      points,
      color: pen.color,
      width: pen.width,
      frame,
      path: frame.querySelector("path")!,
    };
  },
  true,
);
// the press would else place a caret, open a cell or follow a link
(["mousedown", "click", "dblclick"] as const).forEach((type) => {
  document.addEventListener(
    type,
    (event) => {
      if (pressedLayer(event) !== null) {
        event.preventDefault();
        event.stopPropagation();
      }
    },
    true,
  );
});
document.addEventListener("pointermove", (event) => {
  if (drawing !== null && event.pointerId === drawing.pointer) {
    moveTo(event);
  }
});
document.addEventListener("pointerup", (event) => {
  if (drawing === null || event.pointerId !== drawing.pointer) {
    return;
  }
  moveTo(event);
  const ended = drawing;
  dropDrawing();
  if (ended.points !== undefined) {
    strokes()!.insert(ended.layer, {
      points: ended.points,
      color: ended.color,
      width: ended.width,
    });
    return;
  }
  // another participant may have taken one meanwhile
  const taken = ended.taken.filter((frame) => frame.isConnected);
  if (taken.length > 0) {
    strokes()!.erase(taken);
  }
});
document.addEventListener("pointercancel", (event) => {
  if (drawing !== null && event.pointerId === drawing.pointer) {
    dropDrawing();
  }
});

export function getTool() {
  return tool;
}

/// Has the pen draw with @p style, one left out staying. False, and nothing
/// changed, where it is no colour or no width.
export function setPen(style: Partial<PenStyle>) {
  const next = Object.assign({}, pen, style);
  if (
    !/^#[0-9a-f]{6}$/i.test(next.color) ||
    !/^(\d+(\.\d+)?|\.\d+)(cm|mm|in|pt|pc|px)$/.test(next.width) ||
    !(parseFloat(next.width) > 0)
  ) {
    return false;
  }
  pen = { color: next.color, width: next.width };
  return true;
}
