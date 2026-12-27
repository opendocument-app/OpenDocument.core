// The frames of a page: their boxes, the handles on the selected one, and the
// marks of the active and the empty ones.

import { pictureOf } from "./caret.ts";
import { dragged } from "./frame-geometry.ts";
import { idOf } from "./model.ts";
import type { Step } from "./steps.ts";
import { centimetres, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

type BoxKey = "x" | "y" | "width" | "height";

/// The place and size of a frame, as CSS lengths.
export type Box = Record<BoxKey, string>;

// the properties the renderer writes a frame's box into, by `setFrameBox`
// key
const boxProperties: Record<BoxKey, "left" | "top" | "width" | "height"> = {
  x: "left",
  y: "top",
  width: "width",
  height: "height",
};

/// Whether @p frame takes a place as well as a size: one the page places
/// itself, as on a slide, not one in the flow of the text, nor one an odf
/// transform places, which turns it about its corner.
function isPlaced(frame: HTMLElement) {
  return (
    frame.style.position === "absolute" &&
    !/^0(px)? 0(px)?/.test(frame.style.transformOrigin)
  );
}

/// The handles of a frame: the edges resize it. Moving takes a layer over the
/// frame where it is held `whole`, and else its border, so that a press inside
/// still places the caret.
function drawHandles(frame: HTMLElement, whole: boolean) {
  const handles = document.createElement("div");
  handles.className = "odr-frame-handles";
  handles.setAttribute("contenteditable", "false");
  const add = (kind: string, side?: string) => {
    const handle = document.createElement("div");
    handle.className = "odr-frame-handle";
    handle.setAttribute("data-odr-handle", kind);
    if (side !== undefined) {
      handle.setAttribute("data-odr-side", side);
    }
    handles.appendChild(handle);
  };
  if (!isPlaced(frame)) {
    add("se");
    return handles;
  }
  if (whole) {
    add("move");
  } else {
    ["n", "e", "s", "w"].forEach((side) => add("move", side));
  }
  ["n", "e", "s", "w", "nw", "ne", "se", "sw"].forEach((kind) => add(kind));
  return handles;
}

/// How far a finger strays in a tap, in pixels on screen.
const tapSlop = 8;

export class Frames extends Part<TextEditor> {
  private get state() {
    return this.owner.state;
  }

  /// Whether the handles are for a frame held whole.
  private whole = false;
  /// Whether a finger is what presses, as far as the page has seen.
  private touch = navigator.maxTouchPoints > 0;

  private activePage: HTMLElement | null = null;

  /// States @p box, lengths by `setFrameBox` key, on @p frame.
  setFrameBox(frame: HTMLElement, box: Partial<Box>): Step {
    const before: Partial<Box> = {};
    const from: Partial<Box> = {};
    const shown = this.owner.model.shownOf(frame)!;
    const laidOut = {
      x: shown.offsetLeft,
      y: shown.offsetTop,
      width: shown.offsetWidth,
      height: shown.offsetHeight,
    };
    (Object.keys(box) as BoxKey[]).forEach((key) => {
      before[key] = frame.style[boxProperties[key]];
      // the op states a length also where the file leaves it open
      from[key] = /\d/.test(before[key])
        ? before[key]
        : centimetres(laidOut[key]);
    });
    const assign = (lengths: Partial<Box>) => {
      (Object.keys(lengths) as BoxKey[]).forEach((key) => {
        frame.style[boxProperties[key]] = lengths[key]!;
      });
    };
    return {
      ops: [{ op: "setFrameBox", id: idOf(frame), from, box }],
      apply() {
        assign(box);
      },
      revert() {
        assign(before);
      },
    };
  }

  /// The frame the caret is in, null where its box cannot be edited.
  private enteredFrame() {
    return this.activeFrame !== null &&
      this.activeFrame.hasAttribute("data-odr-id") &&
      this.api.editing.scope() !== "paragraph"
      ? this.activeFrame
      : null;
  }

  /// Draws handles on the frame the selection holds whole or the caret is in,
  /// and takes them off any other.
  markSelectedFrame() {
    const held = this.api.editing.isEnabled()
      ? this.owner.caret.selectedWhole()
      : null;
    const whole = held !== null;
    const frame = !whole
      ? this.enteredFrame()
      : held.tagName !== "BR" && held.tagName !== "TABLE"
        ? this.owner.model.shownOf(held)
        : null;
    if (
      (this.state.handles?.parentNode ?? null) === frame &&
      this.whole === whole
    ) {
      return;
    }
    if (this.state.handles !== null) {
      this.state.handles.parentNode!.removeChild(this.state.handles);
      this.state.handles = null;
    }
    if (frame === null) {
      return;
    }
    this.whole = whole;
    this.state.handles = drawHandles(frame, whole);
    this.sizeHandles();
    frame.appendChild(this.state.handles);
  }

  /// Has the handles keep their size on screen, as `document.css` draws them.
  readonly sizeHandles = () => {
    const handles = this.state.handles;
    if (handles !== null) {
      handles.classList.toggle("odr-frame-handles-touch", this.touch);
      handles.style.setProperty(
        "--odr-pinch",
        String(window.visualViewport?.scale ?? 1),
      );
    }
  };

  // A handle resizes the frame from its edge, the move layer or the border of
  // a placed frame moves it; the frame follows the pointer and the box is one
  // edit, on release. A press that does not move puts the caret where it was
  // on the move layer, and selects the frame whole on the border.
  readonly onHandleDown = (event: PointerEvent) => {
    const touch = event.pointerType === "touch";
    if (touch !== this.touch) {
      this.touch = touch;
      this.sizeHandles();
    }
    const kind =
      this.state.handles !== null && event.button === 0
        ? (event.target as Element).getAttribute("data-odr-handle")
        : null;
    if (
      kind === null ||
      !this.state.handles!.contains(event.target as Element)
    ) {
      return;
    }
    event.preventDefault();
    const frame = this.state.handles!.parentNode as HTMLElement;
    // the box as the renderer wrote it, which layout rounds to pixels
    const start = {
      x: event.clientX,
      y: event.clientY,
      left: pixels(frame.style.left, frame.offsetLeft),
      top: pixels(frame.style.top, frame.offsetTop),
      width: pixels(frame.style.width, frame.offsetWidth),
      height: pixels(frame.style.height, frame.offsetHeight),
    };
    const zoom = frame.getBoundingClientRect().width / start.width || 1;
    const before = {} as Box;
    (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
      before[key] = frame.style[boxProperties[key]];
    });
    let box: Partial<Box> | null = null;
    const target = event.target as HTMLElement;
    try {
      target.setPointerCapture(event.pointerId);
    } catch {
      // a pointer the browser did not report, as a script dispatches one
    }

    const slop = touch ? tapSlop / (window.visualViewport?.scale ?? 1) : 0;
    const follow = (moved: PointerEvent) => {
      const strayed = Math.hypot(
        moved.clientX - start.x,
        moved.clientY - start.y,
      );
      if (box === null && strayed < slop) {
        return;
      }
      const dx = (moved.clientX - start.x) / zoom;
      const dy = (moved.clientY - start.y) / zoom;
      const to = dragged(start, kind, dx, dy);
      box = {};
      if (to.left !== start.left || to.top !== start.top) {
        box.x = centimetres(to.left);
        box.y = centimetres(to.top);
      }
      if (to.width !== start.width || to.height !== start.height) {
        box.width = centimetres(to.width);
        box.height = centimetres(to.height);
      }
      (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
        frame.style[boxProperties[key]] =
          box![key] === undefined ? before[key] : box![key];
      });
    };
    const end = this.context.own(() => {
      target.removeEventListener("pointermove", follow);
      target.removeEventListener("pointerup", release);
      target.removeEventListener("pointercancel", release);
      (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
        frame.style[boxProperties[key]] = before[key];
      });
    });
    const release = (ended: PointerEvent) => {
      end();
      const moved = box !== null && Object.keys(box).length > 0;
      if (ended.type === "pointerup" && moved) {
        this.state.gesture += 1;
        if (this.api.editing.scope() === "paragraph") {
          this.owner.model.refuse(null, "outOfScope", null);
          return;
        }
        this.owner.model.withView(() => {
          this.owner.history.perform(
            this.setFrameBox(this.owner.model.modelOf(frame)!, box!),
          );
        });
        return;
      }
      if (ended.type === "pointerup" && target.hasAttribute("data-odr-side")) {
        this.owner.caret.selectWhole(this.owner.model.modelOf(frame)!);
        return;
      }
      if (ended.type === "pointerup" && kind === "move") {
        this.state.handles!.parentNode!.removeChild(this.state.handles!);
        this.state.handles = null;
        const at = document.caretRangeFromPoint
          ? document.caretRangeFromPoint(ended.clientX, ended.clientY)
          : null;
        if (at !== null) {
          window.getSelection()!.removeAllRanges();
          window.getSelection()!.addRange(at);
        }
      }
    };
    target.addEventListener("pointermove", follow);
    target.addEventListener("pointerup", release);
    target.addEventListener("pointercancel", release);
  };

  // a press on a picture selects it whole, which a browser does not do
  readonly onFrameDown = (event: MouseEvent) => {
    if (!this.api.editing.isEnabled() || event.button !== 0) {
      return;
    }
    const pressed = this.owner.model.modelOf(event.target as HTMLElement);
    const picture =
      pressed === null ? null : pictureOf(pressed, this.owner.model.root);
    // a comment, a table and a shape have text of their own, where a press
    // puts the caret; a shape is selected beside it
    if (
      picture !== null &&
      !/^(X-ANNOTATION|TABLE)$/.test(picture.tagName) &&
      !picture.contains(pressed!.closest("x-p"))
    ) {
      event.preventDefault();
      this.owner.caret.selectWhole(picture);
    }
  };

  // On a slide or a drawing page the frame the caret is in, and every empty
  // one, are marked for `document.css`. A text document's frames are left
  // alone: its pages may be a projection that watches the source's attributes.

  private activeFrame: HTMLElement | null = null;

  markActiveFrame() {
    const page = this.api.editing.isEnabled()
      ? this.owner.model.selectedPage()
      : null;
    // a slide or a text box just inserted is entered before it was marked
    if (page !== this.activePage) {
      this.markFrames(page);
      this.activePage = page;
    }
    const node = page === null ? null : window.getSelection()!.anchorNode;
    const element =
      node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
    const frame = element
      ? element.closest<HTMLElement>(".odr-text-frame")
      : null;
    if (frame === this.activeFrame) {
      return;
    }
    if (this.activeFrame !== null) {
      this.activeFrame.classList.remove("odr-text-frame-active");
    }
    if (frame !== null) {
      frame.classList.add("odr-text-frame-active");
    }
    this.activeFrame = frame;
  }

  // a lazy slide fills after the mode was turned on
  readonly onChunkFilled = (event: Event) => {
    if (this.api.editing.isEnabled()) {
      this.markFrames(event.target as HTMLElement);
    }
  };

  unmarkFrames() {
    this.context
      .findAll(".odr-text-frame-empty")
      .forEach((frame) => frame.classList.remove("odr-text-frame-empty"));
  }

  /// Marks the empty frames of @p page, or of every page where it is
  /// undefined; a null page is none.
  markFrames(page?: HTMLElement | null) {
    const scopes =
      page === undefined
        ? this.owner.model.pages()
        : page === null
          ? []
          : [page];
    scopes.forEach((scope) => {
      scope.querySelectorAll(".odr-text-frame").forEach((frame) => {
        const empty = Array.from(frame.querySelectorAll("x-p")).every(
          (paragraph) => paragraph.textContent === "",
        );
        frame.classList.toggle("odr-text-frame-empty", empty);
      });
    });
  }
}
