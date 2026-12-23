// Pictures, in the text and on a page.

import { odr } from "../odr.ts";
import type { Op } from "../odr.ts";
import type { ElementId, InsertImageRequest } from "../../page-api";
import { rangeOf, selectWhole } from "./caret.ts";
import { insertAt, restore } from "./edits.ts";
import { gesturePage, structureAllowed } from "./gestures.ts";
import { perform, unordered } from "./history.ts";
import {
  idOf,
  lineBoxOf,
  mint,
  outOfScope,
  pageIdOf,
  pages,
  paragraphOf,
  refreshLineBox,
  refuse,
} from "./model.ts";
import { state } from "./state.ts";
import type { ElementStep, Where } from "./steps.ts";
import { centimetres, FIXED_LENGTH, pixels } from "./values.ts";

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

/// A picture of @p image (`{data, type, width, height}`) as a character,
/// placed as `insertLineBreak` places a line break.
export function insertImage(
  anchor: HTMLElement,
  where: Where,
  image: Picture,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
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
export function placeImage(
  page: HTMLElement,
  image: Picture,
  given?: ElementId,
): ElementStep {
  const id = given === undefined ? mint() : given;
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
    apply() {
      page.insertBefore(frame, given === undefined ? null : unordered(page));
    },
    revert() {
      page.removeChild(frame);
    },
  };
}

const IMAGE_TYPES = ["image/png", "image/jpeg", "image/gif"];
/// 10 MiB, base64-encoded, as core takes it
const IMAGE_DATA_LIMIT = Math.floor((10 * 1024 * 1024) / 3) * 4;

/// A picture of @p request `{data, type, width, height}`, `data` base64 and
/// the lengths CSS in a fixed unit: in a document of pages, on the
/// `page`-th or `gesturePage`, at `x` and `y` or in its middle; in text, at
/// the caret, in place of what it covers.
export function insertPicture(request: InsertImageRequest) {
  const detail = { type: request.type === undefined ? null : request.type };
  if (!structureAllowed(detail, "picture")) {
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
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  const image: Picture = {
    data: request.data,
    type: request.type,
    width: request.width,
    height: request.height,
  };

  if (request.page !== undefined || pages().length > 0) {
    const page =
      request.page === undefined ? gesturePage() : pages()[request.page];
    if (page === null || page === undefined) {
      odr.editing.refuse("unsupportedEdit", detail);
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
      odr.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    state.gesture += 1;
    const placed = perform(placeImage(page, image));
    selectWhole(placed.element);
    return true;
  }

  const at = rangeOf({});
  if (at === null || outOfScope(at)) {
    refuse(null, at === null ? "range" : "outOfScope", at);
    return false;
  }
  state.gesture += 1;
  const caret = insertAt(at, (anchor, where) =>
    insertImage(anchor, where, image),
  );
  if (caret === null) {
    refuse(null, "range", at);
    return false;
  }
  restore(caret);
  return true;
}
