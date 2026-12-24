// Where the local selection is, as it travels, and where the selections of
// the other participants show.

import type { Boundary, Point, ShownSelection } from "../odr.ts";
import type {
  EditSelection,
  ElementId,
  FrameSelection,
  SlideSelection,
  TextSelection,
} from "../../page-api";
import { placeOf } from "./caret.ts";
import { idOf, pageIdOf, runsOf, selectedPage } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

function collapsedAt(point: Boundary) {
  const range = document.createRange();
  range.setStart(point[0], point[1]);
  return range;
}

export class Presence extends Part<TextEditor> {
  /// The DOM point (@p container, @p offset) as a selection travels:
  /// `{element, offset}`, a run and an offset into its text, or a paragraph
  /// that holds none. Null outside both.
  private addressOf(container: Node, offset: number): Point | null {
    const view = this.owner.model.viewAdapter();
    if (view) {
      const point = view.sourceBoundary(view.sourcePoint(container, offset));
      if (!point) {
        return null;
      }
      container = point[0];
      offset = point[1];
    }
    const place = placeOf(container, offset, "start");
    if (place === null) {
      return null;
    }
    return place.run !== null
      ? { element: idOf(place.run), offset: place.offset }
      : { element: idOf(place.paragraph), offset: 0 };
  }

  /// The local selection in the text, or a frame, null for neither.
  private selectionInText(
    selection: Selection,
  ): TextSelection | FrameSelection | null {
    if (!selection.isCollapsed) {
      const view = this.owner.model.viewAdapter();
      const range = view
        ? view.inputRange(selection.getRangeAt(0))
        : selection.getRangeAt(0);
      const frame = range ? this.owner.caret.wholeIn(range) : null;
      if (frame !== null) {
        return { frame: idOf(frame) };
      }
    }
    const anchor = this.addressOf(
      selection.anchorNode!,
      selection.anchorOffset,
    );
    const focus = this.addressOf(selection.focusNode!, selection.focusOffset);
    return anchor === null || focus === null
      ? null
      : { ranges: [{ anchor, focus }] };
  }

  /// The local selection as `collaborative-editing.md` presence item 2
  /// addresses it, with the slide it is on; null where it is in neither text
  /// nor a slide.
  readonly presence = (): EditSelection | null => {
    const selection = window.getSelection();
    if (selection === null || selection.anchorNode === null) {
      return null;
    }
    const found = this.selectionInText(selection);
    const page = selectedPage();
    if (page === null) {
      return found;
    }
    return Object.assign({ slide: pageIdOf(page) }, found);
  };

  /// The model's DOM point @p position names, null where the page lacks its
  /// element. A paragraph stands for the start of its first run.
  private pointOf(position: Point): Boundary | null {
    let element = this.owner.model.addressed(position.element);
    if (element === null) {
      return null;
    }
    let offset = position.offset;
    if (element.tagName === "X-P") {
      const first = runsOf(element)[0];
      if (first === undefined) {
        return [element, 0];
      }
      element = first;
      offset = 0;
    }
    const walker = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
    let last: Text | null = null;
    while (walker.nextNode()) {
      const node = walker.currentNode as Text;
      if (offset <= node.data.length) {
        return [node, offset];
      }
      offset -= node.data.length;
      last = node;
    }
    return last === null ? [element, 0] : [last, last.data.length];
  }

  /// Where @p position shows: in the pages a view projects, or the model.
  private shownPoint(position: Point) {
    const point = this.pointOf(position);
    const view = this.owner.model.viewAdapter();
    if (point === null || !view) {
      return point;
    }
    const node =
      point[0].nodeType === 1 ? (point[0] as Element) : point[0].parentElement!;
    const owner = node.closest("x-s[data-odr-id], x-p[data-odr-id]")!;
    return view.viewPoint({
      element: owner,
      offset: view.offsetIn(owner, point[0], point[1]),
    });
  }

  /// What shows @p id: in the pages a view projects, every piece of it.
  private shownElements(id: ElementId) {
    if (!this.owner.model.viewAdapter()) {
      const element = this.owner.model.addressed(id);
      return element === null ? [] : [element];
    }
    return Array.from(
      this.context.findAll(`[data-odr-source-id="${String(id)}"]`),
    );
  }

  /// The ranges, caret and outlined boxes @p selection shows now, for
  /// `odr.highlight`.
  readonly shownSelection = (
    selection: Partial<SlideSelection>,
  ): ShownSelection => {
    const ranges: Range[] = [];
    let caret: Range | null = null;
    if (selection.frame !== undefined) {
      const shown = this.shownElements(selection.frame);
      return {
        ranges,
        caret,
        boxes: shown,
        target: shown[0] || this.owner.model.addressed(selection.frame),
      };
    }
    if (selection.ranges === undefined) {
      // on a slide, but in none of its text
      const slide = this.context.find(
        `[data-odr-page="${String(selection.slide)}"]`,
      );
      return {
        ranges,
        caret,
        boxes: slide === null ? [] : [slide],
        target: slide,
      };
    }
    selection.ranges.forEach((range) => {
      const anchor = this.shownPoint(range.anchor);
      const focus = this.shownPoint(range.focus);
      if (anchor === null || focus === null) {
        return;
      }
      caret = collapsedAt(focus);
      const tinted = collapsedAt(anchor);
      if (tinted.comparePoint(focus[0], focus[1]) < 0) {
        tinted.setStart(focus[0], focus[1]);
        tinted.setEnd(anchor[0], anchor[1]);
      } else {
        tinted.setEnd(focus[0], focus[1]);
      }
      if (!tinted.collapsed) {
        ranges.push(tinted);
      }
    });
    const last = selection.ranges[selection.ranges.length - 1];
    const at = last === undefined ? null : this.pointOf(last.focus);
    if (caret === null && at !== null && this.owner.model.viewAdapter()) {
      // a view lays its pages out from the start, so what it has not is below
      return { ranges, caret, away: "bottom" };
    }
    const target =
      at === null
        ? null
        : at[0].nodeType === 1
          ? (at[0] as Element)
          : at[0].parentElement;
    return { ranges, caret, target };
  };

  /// Whether position @p pair[0] comes before @p pair[1] in the text.
  readonly precedes = (pair: [Point, Point]) => {
    const first = this.pointOf(pair[0]);
    const second = this.pointOf(pair[1]);
    return (
      first !== null &&
      second !== null &&
      collapsedAt(first).comparePoint(second[0], second[1]) >= 0
    );
  };
}
