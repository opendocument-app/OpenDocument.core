// Pictures, in the text and on a page.

import type { Op } from "../odr.ts";
import type { ElementId, InsertImageRequest } from "../../page-api";
import {
  idOf,
  lineBoxOf,
  pageIdOf,
  paragraphOf,
  refreshLineBox,
} from "./model.ts";
import type { ElementStep, Where } from "./steps.ts";
import { centimetres, FIXED_LENGTH, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

/// A picture file, `data` in base64, and its size as CSS lengths.
export interface Picture {
  data: string;
  type: string;
  width: string;
  height: string;
  /// Its place on a page.
  x?: string;
  y?: string;
}

/// The frame the renderer draws around a picture of @p image, placed by
/// @p style, the `img` filling it.
function pictureFrame(image: Picture, id: ElementId, style: string) {
  const frame = document.createElement("div");
  frame.setAttribute(
    "style",
    `${style}width:${image.width};height:${image.height};`,
  );
  frame.setAttribute("data-odr-id", String(id));
  const picture = document.createElement("img");
  picture.setAttribute(
    "style",
    "position:absolute;left:0;top:0;width:100%;height:100%",
  );
  picture.setAttribute("alt", "");
  picture.setAttribute("src", `data:${image.type};base64,${image.data}`);
  frame.appendChild(picture);
  return frame;
}

/// The `insertImage` op of @p image, yet to be placed.
function imageOp(image: Picture, id: ElementId): Op {
  return {
    op: "insertImage",
    id,
    data: image.data,
    type: image.type,
    width: image.width,
    height: image.height,
  };
}

const IMAGE_TYPES = ["image/png", "image/jpeg", "image/gif"];

/// 10 MiB, base64-encoded, as core takes it
const IMAGE_DATA_LIMIT = Math.floor((10 * 1024 * 1024) / 3) * 4;

export class Pictures extends Part<TextEditor> {
  /// A picture of @p image (`{data, type, width, height}`) as a character,
  /// placed as `insertLineBreak` places a line break.
  insertImage(
    anchor: HTMLElement,
    where: Where,
    image: Picture,
    given?: ElementId,
  ): ElementStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const frame = pictureFrame(
      image,
      id,
      "position:relative;display:inline-block;",
    );
    const paragraph = where === "parent" ? anchor : paragraphOf(anchor)!;
    const op = imageOp(image, id);
    op[where] = idOf(anchor);
    return {
      element: frame,
      ops: [op],
      apply() {
        const parent = where === "parent" ? anchor : anchor.parentNode!;
        const before =
          where === "parent"
            ? lineBoxOf(anchor)
            : where === "after"
              ? anchor.nextSibling
              : anchor;
        parent.insertBefore(frame, before);
        refreshLineBox(paragraph);
      },
      revert() {
        frame.parentNode!.removeChild(frame);
        refreshLineBox(paragraph);
      },
    };
  }

  /// A picture of @p image on the slide or drawing page @p page, at
  /// `image.x` and `image.y`.
  placeImage(
    page: HTMLElement,
    image: Picture,
    given?: ElementId,
  ): ElementStep {
    const id = given === undefined ? this.owner.model.mint() : given;
    const frame = pictureFrame(
      image,
      id,
      `display:block;position:absolute;left:${image.x};top:${image.y};`,
    );
    const op = imageOp(image, id);
    op.page = pageIdOf(page);
    op.x = image.x;
    op.y = image.y;
    return {
      element: frame,
      ops: [op],
      apply: () => {
        page.insertBefore(
          frame,
          given === undefined ? null : this.owner.history.unordered(page),
        );
      },
      revert() {
        page.removeChild(frame);
      },
    };
  }

  /// A picture of @p request `{data, type, width, height}`, `data` base64 and
  /// the lengths CSS in a fixed unit: in a document of pages, on the
  /// `page`-th or `gesturePage`, at `x` and `y` or in its middle; in text, at
  /// the caret, in place of what it covers.
  insertPicture(request: InsertImageRequest) {
    const detail = { type: request.type === undefined ? null : request.type };
    if (!this.owner.gestures.structureAllowed(detail, "picture")) {
      return false;
    }
    const valid =
      typeof request.data === "string" &&
      request.data !== "" &&
      request.data.length <= IMAGE_DATA_LIMIT &&
      IMAGE_TYPES.indexOf(request.type) !== -1 &&
      [request.width, request.height].every(
        (length) => typeof length === "string" && FIXED_LENGTH.test(length),
      ) &&
      parseFloat(request.width) > 0 &&
      parseFloat(request.height) > 0;
    if (!valid) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    const image: Picture = {
      data: request.data,
      type: request.type,
      width: request.width,
      height: request.height,
    };

    if (request.page !== undefined || this.owner.model.pages().length > 0) {
      const page =
        request.page === undefined
          ? this.owner.gestures.gesturePage()
          : this.owner.model.pages()[request.page];
      if (page === null || page === undefined) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      // in the middle of the page by default
      const centred = function (side: "width" | "height") {
        const free =
          parseFloat(getComputedStyle(page)[side]) - pixels(image[side], 0);
        return centimetres(Math.max(free / 2, 0));
      };
      image.x = request.x === undefined ? centred("width") : request.x;
      image.y = request.y === undefined ? centred("height") : request.y;
      if (
        ![image.x, image.y].every(
          (length) => typeof length === "string" && FIXED_LENGTH.test(length),
        )
      ) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      this.owner.state.gesture += 1;
      const placed = this.owner.history.perform(this.placeImage(page, image));
      this.owner.caret.selectWhole(placed.element);
      return true;
    }

    const at = this.owner.caret.rangeOf({});
    if (at === null || this.owner.model.outOfScope(at)) {
      this.owner.model.refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    this.owner.state.gesture += 1;
    const caret = this.owner.edits.insertAt(at, (anchor, where) =>
      this.insertImage(anchor, where, image),
    );
    if (caret === null) {
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    this.owner.edits.restore(caret);
    return true;
  }
}
