// The lines of the pen: where they go, and putting one in.

import type { Op, Stroke, Strokes } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { idOf, MARKER, pageIdOf, takesNoRoom } from "./model.ts";
import type { ElementStep } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

export class PenStrokes extends Part<TextEditor> {
  readonly calls: Strokes = {
    offered: () => {
      return (
        this.api.editing.scope() !== "paragraph" &&
        this.owner.model.offers("data-odr-inserts", "stroke") &&
        (this.owner.model.pages().length > 0 || this.textRoot() !== null)
      );
    },
    ready: (detail) => {
      if (!this.owner.gestures.structureAllowed(detail, "stroke")) {
        return false;
      }
      if (this.owner.model.pages().length === 0 && this.textRoot() === null) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      this.owner.composition.finishComposition();
      return true;
    },
    layerAt: (event) => {
      const text = this.textRoot();
      if (text !== null) {
        const shown = this.owner.model.viewAdapter()
          ? (event.target as Element).closest(".odr-pagination-page")
          : text;
        return shown === null || !text.contains(event.target as Element)
          ? null
          : this.api.editing.getTool() === "eraser"
            ? (shown as HTMLElement)
            : this.nearestParagraph(shown, event);
      }
      const page = (event.target as Element).closest<HTMLElement>(
        "[data-odr-page]",
      );
      return this.owner.model.pages().indexOf(page!) === -1 ? null : page;
    },
    insert: (layer, stroke) => {
      const model = this.owner.model.modelOf(layer);
      // another participant may have taken it meanwhile
      if (model === null || !model.isConnected) {
        return;
      }
      this.owner.state.gesture += 1;
      this.owner.history.perform(this.insertStroke(model, stroke));
    },
    erase: (frames) => {
      this.owner.state.gesture += 1;
      // one after the other, or an undo would put one ahead of a neighbour
      // still gone; the view may show others after the first
      this.owner.model.withView(() => {
        frames.map(this.owner.model.modelOf).forEach((frame) => {
          this.owner.history.perform(this.owner.removed.removeElement(frame!));
        });
      });
    },
  };

  /// @p stroke, as `strokeFrame` takes it, on @p layer: a page, or a paragraph,
  /// ahead of whose text it then stands as in the file.
  insertStroke(
    layer: HTMLElement,
    stroke: Stroke,
    given?: ElementId,
  ): ElementStep {
    const onPage = layer.hasAttribute("data-odr-page");
    const id = given === undefined ? this.owner.model.mint() : given;
    const op: Op = {
      op: "insertStroke",
      id,
      points: stroke.points,
      color: stroke.color,
      width: stroke.width,
    };
    if (onPage) {
      op.page = pageIdOf(layer);
    } else {
      op.paragraph = idOf(layer);
    }
    const frame = this.parts.editing.strokeFrame(stroke);
    frame.setAttribute("data-odr-id", String(id));
    return {
      element: frame,
      ops: [op],
      apply: () => {
        const own =
          given === undefined ? null : this.owner.history.unordered(layer);
        let next: Node | null = onPage ? own : layer.firstChild;
        // past the lines drawn before, to lie over them
        while (
          !onPage &&
          next !== own &&
          next !== null &&
          next.nodeType === 1 &&
          ((next as Element).matches(MARKER) || takesNoRoom(next))
        ) {
          next = next.nextSibling;
        }
        layer.insertBefore(frame, next);
      },
      revert() {
        frame.remove();
      },
    };
  }

  /// What holds the text of a text document, or null.
  private textRoot() {
    return this.context.find("[data-odr-pagination]");
  }

  /// The paragraph shown in @p text a line drawn from @p event on hangs on:
  /// the nearest one, not of a comment or a text box, nor one that goes on from
  /// the page before: a line is placed from where its paragraph starts.
  private nearestParagraph(
    text: Element,
    event: MouseEvent,
  ): HTMLElement | null {
    const view = this.owner.model.viewAdapter();
    let nearest: HTMLElement | null = null;
    let least = Infinity;
    text
      .querySelectorAll<HTMLElement>(
        view ? "x-p[data-odr-source-id]" : "x-p[data-odr-id]",
      )
      .forEach((paragraph) => {
        const box = paragraph.getBoundingClientRect();
        if (
          box.height === 0 ||
          paragraph.closest("aside,.odr-text-frame") !== null ||
          (view && view.mapping(paragraph)!.start > 0)
        ) {
          return;
        }
        const away = Math.hypot(
          Math.max(box.left - event.clientX, 0, event.clientX - box.right),
          Math.max(box.top - event.clientY, 0, event.clientY - box.bottom),
        );
        if (away < least) {
          nearest = paragraph;
          least = away;
        }
      });
    return nearest;
  }
}
