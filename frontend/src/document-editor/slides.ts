// Slides and text boxes. A new one clones a template, the renderer's output
// for what an insert copies (`structure-editing.md` section 6).

import { odr } from "../odr.ts";
import type { Op, Refusal } from "../odr.ts";
import type {
  ElementId,
  InsertSlideRequest,
  InsertTextBoxRequest,
  MoveSlideRequest,
  RemoveSlideRequest,
} from "../../page-api";
import type { Box } from "./frames.ts";
import { caretInto, gesturePage, structureAllowed } from "./gestures.ts";
import { perform, unordered } from "./history.ts";
import { mint, pageIdOf, pages } from "./model.ts";
import { leaving, removed } from "./removed.ts";
import { state } from "./state.ts";
import type { Step } from "./steps.ts";
import { FIXED_LENGTH } from "./values.ts";

/// A clone of a template: the created ids by the attribute that lists them,
/// and the elements by id.
interface Instance {
  fragment: DocumentFragment;
  ids: Record<string, ElementId[]>;
  elements: Record<string, HTMLElement>;
}

interface SlideStep extends Step {
  slide: HTMLElement;
}

interface FrameStep extends Step {
  frame: HTMLElement;
}

function slideTemplates() {
  return Array.from(
    document.querySelectorAll<HTMLTemplateElement>(
      "template.odr-slide-template",
    ),
  );
}

/// A clone of @p template: a created id on each element its @p attributes
/// list, every other id dropped. @p given holds the ids per attribute that
/// another participant created them under, null for fresh ones.
function instantiate(
  template: HTMLTemplateElement,
  attributes: string[],
  given: Record<string, ElementId[]> | null,
): Instance {
  const fragment = template.content.cloneNode(true) as DocumentFragment;
  const fresh: Record<string, HTMLElement> = {};
  const minted: Record<string, ElementId[]> = {};
  attributes.forEach((attribute) => {
    minted[attribute] = (template.getAttribute(attribute) || "")
      .split(" ")
      .filter((id) => id !== "")
      .map((id, at) => {
        const element = fragment.querySelector<HTMLElement>(
          `[data-odr-id="${id}"]`,
        );
        const created = given === null ? mint() : given[attribute][at];
        if (element !== null) {
          fresh[created] = element;
        }
        return created;
      });
  });
  fragment.querySelectorAll("[data-odr-id]").forEach((element) => {
    element.removeAttribute("data-odr-id");
  });
  Object.keys(fresh).forEach((id) => {
    fresh[id].setAttribute("data-odr-id", id);
  });
  return { fragment, ids: minted, elements: fresh };
}

/// The step that puts a slide of the @p layout -th template at @p index;
/// @p given is the op of another participant's, for its ids.
export function slideInsertion(
  index: number,
  layout: number,
  given?: Op,
): SlideStep {
  const all = pages();
  const page = instantiate(
    slideTemplates()[layout],
    ["data-odr-frames", "data-odr-paragraphs"],
    given === undefined
      ? null
      : {
          "data-odr-frames": given.frames,
          "data-odr-paragraphs": given.paragraphs,
        },
  );
  const id = given === undefined ? mint() : given.id;
  const slide = page.fragment.querySelector<HTMLElement>(".odr-page-outer")!;
  slide.setAttribute("data-odr-page", String(id));
  // a page background's rule may come with it
  const nodes = Array.from(page.fragment.childNodes);
  const parent = all[0].parentNode!;
  const before =
    index < all.length ? all[index] : all[all.length - 1].nextSibling;
  return {
    slide,
    ops: [
      {
        op: "insertSlide",
        index,
        layout,
        id,
        frames: page.ids["data-odr-frames"],
        paragraphs: page.ids["data-odr-paragraphs"],
      },
    ],
    apply() {
      nodes.forEach((node) => {
        parent.insertBefore(node, before);
      });
    },
    revert() {
      nodes.forEach((node) => {
        parent.removeChild(node);
      });
    },
  };
}

export function slideRemoval(slide: HTMLElement): Step {
  const parent = slide.parentNode!;
  const next = slide.nextSibling;
  const id = pageIdOf(slide);
  return {
    ops: [{ op: "removeSlide", page: id }],
    apply() {
      leaving(slide);
      removed.set(String(id), slide);
      parent.removeChild(slide);
    },
    revert() {
      removed.delete(String(id));
      parent.insertBefore(slide, next);
    },
  };
}

export function slideMove(slide: HTMLElement, index: number): Step {
  const parent = slide.parentNode!;
  const next = slide.nextSibling;
  const all = pages();
  const others = all.filter((page) => page !== slide);
  const before =
    index < others.length
      ? others[index]
      : others[others.length - 1].nextSibling;
  return {
    ops: [
      {
        op: "moveSlide",
        page: pageIdOf(slide),
        from: all.indexOf(slide),
        index,
      },
    ],
    apply() {
      parent.insertBefore(slide, before);
    },
    revert() {
      parent.insertBefore(slide, next);
    },
  };
}

/// The step that puts a text box at @p box on @p page; @p given is the op
/// of another participant's, for its ids.
export function textBoxInsertion(
  page: HTMLElement,
  box: Box,
  given?: Op,
): FrameStep {
  const made = instantiate(
    document.querySelector<HTMLTemplateElement>(
      "template.odr-text-box-template",
    )!,
    ["data-odr-frame", "data-odr-paragraph"],
    given === undefined
      ? null
      : {
          "data-odr-frame": [given.id],
          "data-odr-paragraph": [given.paragraph],
        },
  );
  const frameId = made.ids["data-odr-frame"][0];
  const frame = made.elements[frameId];
  frame.style.left = box.x;
  frame.style.top = box.y;
  frame.style.width = box.width;
  frame.style.height = box.height;
  return {
    frame,
    ops: [
      {
        op: "insertTextBox",
        page: pageIdOf(page),
        x: box.x,
        y: box.y,
        width: box.width,
        height: box.height,
        id: frameId,
        paragraph: made.ids["data-odr-paragraph"][0],
      },
    ],
    apply() {
      page.insertBefore(frame, given === undefined ? null : unordered(page));
    },
    revert() {
      page.removeChild(frame);
    },
  };
}

/// A box in the middle of @p page, two thirds as wide.
function defaultBox(page: Element): Box {
  const style = getComputedStyle(page);
  const width = parseFloat(style.width);
  const height = parseFloat(style.height);
  const boxWidth = (width * 2) / 3;
  const boxHeight = Math.min(height / 4, 96);
  function cm(pixels: number) {
    return `${Math.round((pixels / 96) * 254) / 100}cm`;
  }
  return {
    x: cm((width - boxWidth) / 2),
    y: cm((height - boxHeight) / 2),
    width: cm(boxWidth),
    height: cm(boxHeight),
  };
}

/// A slide of the @p layout -th template at @p index among the slides;
/// without an index, after `gesturePage`, else last.
export function insertSlide(request: InsertSlideRequest) {
  const layout = request.layout === undefined ? 0 : request.layout;
  const detail = { layout };
  if (!structureAllowed(detail)) {
    return false;
  }
  const all = pages();
  const selected = gesturePage();
  const index =
    request.index !== undefined
      ? request.index
      : selected !== null
        ? all.indexOf(selected) + 1
        : all.length;
  const template = slideTemplates()[layout];
  if (
    template === undefined ||
    all.length === 0 ||
    typeof index !== "number" ||
    index < 0 ||
    index > all.length ||
    index !== Math.floor(index)
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }

  state.gesture += 1;
  const slide = perform(slideInsertion(index, layout)).slide;
  // under a single-page layout, the slide becomes the one shown
  if (odr.chunks !== undefined) {
    odr.chunks.show(slide);
  }
  slide.scrollIntoView({ block: "nearest" });
  caretInto(slide);
  return true;
}

/// The slide a removal or a move takes: the @p page -th, else `gesturePage`.
/// Null on a page without slide templates, which is no presentation or a view
/// of one slide.
function slideOf(request: RemoveSlideRequest) {
  if (slideTemplates().length === 0) {
    return null;
  }
  const slide =
    request.page === undefined ? gesturePage() : pages()[request.page];
  return slide === undefined ? null : slide;
}

/// Removes the @p page -th slide, else `gesturePage`.
export function removeSlide(request: RemoveSlideRequest) {
  const detail = { page: request.page === undefined ? null : request.page };
  if (!structureAllowed(detail)) {
    return false;
  }
  const slide = slideOf(request);
  if (slide === null) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  if (pages().length === 1) {
    odr.editing.refuse("lastPage", detail);
    return false;
  }

  state.gesture += 1;
  const neighbour = slide.nextElementSibling || slide.previousElementSibling;
  perform(slideRemoval(slide));
  if (neighbour !== null && neighbour.hasAttribute("data-odr-page")) {
    caretInto(neighbour);
  }
  return true;
}

/// The index of the slide a gesture without one takes; null for none.
export function currentSlide() {
  const slide = slideOf({});
  return slide === null ? null : pages().indexOf(slide);
}

/// Puts the @p page -th slide, else `gesturePage`, at @p index among the
/// slides, counted after the move, or @p by places from where it is.
export function moveSlide(request: MoveSlideRequest) {
  const detail: Refusal = {
    page: request.page === undefined ? null : request.page,
    index: request.index === undefined ? null : request.index,
  };
  if (request.by !== undefined) {
    detail.by = request.by;
  }
  if (!structureAllowed(detail)) {
    return false;
  }
  const slide = slideOf(request);
  const all: (HTMLElement | null)[] = pages();
  const from = all.indexOf(slide);
  const index = request.by === undefined ? request.index : from + request.by;
  if (
    slide === null ||
    (request.by !== undefined && request.index !== undefined) ||
    typeof index !== "number" ||
    index < 0 ||
    index >= all.length ||
    index !== Math.floor(index)
  ) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }
  if (from === index) {
    return true;
  }

  state.gesture += 1;
  perform(slideMove(slide, index));
  // under a single-page layout, the slide becomes the one shown
  if (odr.chunks !== undefined) {
    odr.chunks.show(slide);
  }
  slide.scrollIntoView({ block: "nearest" });
  // the next gesture is the same slide's, also where it has no text
  window.getSelection()!.collapse(slide, 0);
  caretInto(slide);
  return true;
}

/// A text box on the @p page -th page, else `gesturePage`, at @p x and @p y
/// and @p width by @p height, each a CSS length in a fixed unit; without any
/// of the four, `defaultBox`.
export function insertTextBox(request: InsertTextBoxRequest) {
  const detail = { page: request.page === undefined ? null : request.page };
  if (!structureAllowed(detail)) {
    return false;
  }
  const page =
    request.page === undefined ? gesturePage() : pages()[request.page];
  const template = document.querySelector("template.odr-text-box-template");
  const placed = (["x", "y", "width", "height"] as const).some(
    (key) => request[key] !== undefined,
  );
  const box = placed || !page ? request : defaultBox(page);
  const lengths = [box.x, box.y, box.width, box.height];
  const valid =
    page !== null &&
    page !== undefined &&
    template !== null &&
    lengths.every(
      (length) => typeof length === "string" && FIXED_LENGTH.test(length),
    ) &&
    parseFloat(box.width!) > 0 &&
    parseFloat(box.height!) > 0;
  if (!valid) {
    odr.editing.refuse("unsupportedEdit", detail);
    return false;
  }

  state.gesture += 1;
  caretInto(perform(textBoxInsertion(page, box as Box)).frame);
  return true;
}
