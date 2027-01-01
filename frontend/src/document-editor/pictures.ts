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
import { imageSize } from "./image-size.ts";
import { centimetres, FIXED_LENGTH, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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

// 16cm, for a text that is not laid out itself, as in pages
const TEXT_WIDTH = 605;

/// The width a picture at @p paragraph has, in CSS pixels.
export function textWidthAt(paragraph: Element) {
  return parseFloat(getComputedStyle(paragraph).width) || TEXT_WIDTH;
}

/// @p image no larger than @p width by @p height in CSS pixels, in its
/// proportions.
export function fitted(
  image: Picture,
  width: number,
  height = Infinity,
): Picture {
  const own = {
    width: pixels(image.width, 0),
    height: pixels(image.height, 0),
  };
  const scale = Math.min(width / own.width, height / own.height, 1);
  return {
    ...image,
    width: centimetres(own.width * scale),
    height: centimetres(own.height * scale),
  };
}

/// The size @p request states, a side left out in the proportions of the file,
/// both at 96 pixels to an inch. Null where it states none.
function sizeOf(request: InsertImageRequest) {
  const width = request.width ?? null;
  const height = request.height ?? null;
  const stated = [width, height].filter((length) => length !== null);
  if (
    !stated.every(
      (length) =>
        typeof length === "string" &&
        FIXED_LENGTH.test(length) &&
        parseFloat(length) > 0,
    )
  ) {
    return null;
  }
  if (width !== null && height !== null) {
    return { width, height };
  }
  const own = imageSize(request.data, request.type);
  if (own === null) {
    return null;
  }
  const scale =
    width !== null
      ? pixels(width, 0) / own.width
      : height !== null
        ? pixels(height, 0) / own.height
        : 1;
  return {
    width: width ?? centimetres(own.width * scale),
    height: height ?? centimetres(own.height * scale),
  };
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

export const IMAGE_TYPES = ["image/png", "image/jpeg", "image/gif"];

/// 10 MiB, base64-encoded, as core takes it
export const IMAGE_DATA_LIMIT = Math.floor((10 * 1024 * 1024) / 3) * 4;

export class Pictures extends Part<DocumentEditor> {
  /// A picture of @p image (`{data, type, width, height}`) as a character,
  /// placed as `insertLineBreak` places a line break.
  insertImageStep(
    anchor: HTMLElement,
    where: Where,
    image: Picture,
    given?: ElementId,
  ): ElementStep {
    const id = given ?? this.owner.model.mint();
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
  placeImageStep(
    page: HTMLElement,
    image: Picture,
    given?: ElementId,
  ): ElementStep {
    const id = given ?? this.owner.model.mint();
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
  /// the lengths CSS in a fixed unit; without either, the size of the file, no
  /// larger than the page or wider than the text. In a document of pages, on the
  /// `page`-th or `gesturePage`, at `x` and `y` or in its middle; in text, at
  /// the caret, in place of what it covers.
  insertPicture(request: InsertImageRequest) {
    const detail = { type: request.type ?? null };
    if (!this.owner.objectGestures.structureAllowed(detail, "picture")) {
      return false;
    }
    const valid =
      typeof request.data === "string" &&
      request.data !== "" &&
      request.data.length <= IMAGE_DATA_LIMIT &&
      IMAGE_TYPES.includes(request.type);
    const size = valid ? sizeOf(request) : null;
    if (size === null) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    const fits = (request.width ?? request.height ?? null) === null;
    let image: Picture = { data: request.data, type: request.type, ...size };

    const index = request.page ?? null;
    if (index !== null || this.owner.model.pages().length > 0) {
      const page =
        index === null
          ? this.owner.objectGestures.gesturePage()
          : this.owner.model.pages()[index];
      if (page === null || page === undefined) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      if (fits) {
        const shown = getComputedStyle(page);
        image = fitted(
          image,
          parseFloat(shown.width),
          parseFloat(shown.height),
        );
      }
      // in the middle of the page by default
      const centred = (side: "width" | "height") => {
        const free =
          parseFloat(getComputedStyle(page)[side]) - pixels(image[side], 0);
        return centimetres(Math.max(free / 2, 0));
      };
      image.x = request.x ?? centred("width");
      image.y = request.y ?? centred("height");
      if (
        ![image.x, image.y].every(
          (length) => typeof length === "string" && FIXED_LENGTH.test(length),
        )
      ) {
        this.parts.editing.refuse("unsupportedEdit", detail);
        return false;
      }
      this.owner.state.gesture += 1;
      const placed = this.owner.history.perform(
        this.placeImageStep(page, image),
      );
      this.owner.caret.selectWhole(placed.element);
      return true;
    }

    const at = this.owner.caret.insertSpan();
    if (at === null || this.owner.model.outOfScope(at)) {
      this.owner.model.refuse(null, at === null ? "range" : "outOfScope", at);
      return false;
    }
    if (fits) {
      image = fitted(image, textWidthAt(at.start.paragraph));
    }
    this.owner.state.gesture += 1;
    const caret = this.owner.edits.insertAt(at, (anchor, where) =>
      this.insertImageStep(anchor, where, image),
    );
    if (caret === null) {
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    this.owner.edits.restore(caret);
    return true;
  }
}
