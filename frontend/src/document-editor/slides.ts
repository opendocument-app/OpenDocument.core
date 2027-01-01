// Slides and text boxes. A new one clones a template, the renderer's output
// for what an insert copies (`structure-editing.md` section 6).

import type { Op, Refusal } from "../odr.ts";
import type {
  ElementId,
  InsertSlideRequest,
  InsertTextBoxRequest,
  MoveSlideRequest,
  RemoveSlideRequest,
} from "../../page-api";
import type { Box } from "./frames.ts";
import { moved, named } from "../indices.ts";
import { pageIdOf } from "./model.ts";
import { leaving } from "./removed.ts";
import type { Step } from "./steps.ts";
import { FIXED_LENGTH } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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

/// The lowest page @p request names, for a refusal; null for none.
function lowest(request: RemoveSlideRequest): number | null {
  return request.page == null ? null : (named(request.page)[0] ?? null);
}

export class Slides extends Part<DocumentEditor> {
  private get objectGestures() {
    return this.owner.objectGestures;
  }

  private get model() {
    return this.owner.model;
  }

  private slideTemplates() {
    return this.context.findAll<HTMLTemplateElement>(
      "template.odr-slide-template",
    );
  }

  /// A clone of @p template: a created id on each element its @p attributes
  /// list, every other id dropped. @p given holds the ids per attribute that
  /// another participant created them under, null for fresh ones.
  private instantiate(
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
          const created =
            given === null ? this.model.mint() : given[attribute][at];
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
  insertSlideStep(index: number, layout: number, given?: Op): SlideStep {
    const all = this.model.pages();
    const page = this.instantiate(
      this.slideTemplates()[layout],
      ["data-odr-frames", "data-odr-paragraphs"],
      given === undefined
        ? null
        : {
            "data-odr-frames": given.frames,
            "data-odr-paragraphs": given.paragraphs,
          },
    );
    const id = given === undefined ? this.model.mint() : given.id;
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

  removeSlideStep(slide: HTMLElement): Step {
    const parent = slide.parentNode!;
    const next = slide.nextSibling;
    const id = pageIdOf(slide);
    return {
      ops: [{ op: "removeSlide", page: id }],
      apply: () => {
        leaving(slide);
        this.owner.removed.elements.set(String(id), slide);
        parent.removeChild(slide);
      },
      revert: () => {
        this.owner.removed.elements.delete(String(id));
        parent.insertBefore(slide, next);
      },
    };
  }

  moveSlideStep(slide: HTMLElement, index: number): Step {
    const parent = slide.parentNode!;
    const next = slide.nextSibling;
    const all = this.model.pages();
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
  insertTextBoxStep(page: HTMLElement, box: Box, given?: Op): FrameStep {
    const made = this.instantiate(
      this.context.find<HTMLTemplateElement>("template.odr-text-box-template")!,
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

  /// A slide of the @p layout -th template at @p index among the slides;
  /// without an index, after `gesturePage`, else last.
  readonly insertSlide = (request: InsertSlideRequest) => {
    const layout = request.layout ?? 0;
    const detail = { layout };
    if (!this.objectGestures.structureAllowed(detail)) {
      return false;
    }
    const all = this.model.pages();
    const selected = this.objectGestures.gesturePage();
    const index =
      request.index ??
      (selected !== null ? all.indexOf(selected) + 1 : all.length);
    const template = this.slideTemplates()[layout];
    if (
      template === undefined ||
      all.length === 0 ||
      typeof index !== "number" ||
      index < 0 ||
      index > all.length ||
      index !== Math.floor(index)
    ) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }

    this.owner.state.gesture += 1;
    const slide = this.owner.history.perform(
      this.insertSlideStep(index, layout),
    ).slide;
    // under a single-page layout, the slide becomes the one shown
    if (this.parts.chunks !== undefined) {
      this.parts.chunks.show(slide);
    }
    this.context.port.reveal(slide, { block: "nearest" });
    this.objectGestures.caretInto(slide);
    return true;
  };

  /// The slides a removal or a move takes, in order: the @p page -th, or each
  /// of a list, else `gesturePage`. Empty where one is missing, and on a page
  /// without slide templates, which is no presentation or a view of one slide.
  private slidesOf(request: RemoveSlideRequest): HTMLElement[] {
    if (this.slideTemplates().length === 0) {
      return [];
    }
    const page = request.page ?? null;
    if (page === null) {
      const slide = this.objectGestures.gesturePage();
      return slide === null ? [] : [slide];
    }
    const all = this.model.pages();
    const indices = named(page);
    return indices.every((i) => all[i] !== undefined)
      ? indices.map((i) => all[i])
      : [];
  }

  /// Removes the @p page -th slide, or each of a list, else `gesturePage`.
  readonly removeSlide = (request: RemoveSlideRequest) => {
    const detail = { page: lowest(request) };
    if (!this.objectGestures.structureAllowed(detail)) {
      return false;
    }
    const slides = this.slidesOf(request);
    if (slides.length === 0) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    const all = this.model.pages();
    const left = all.filter((page) => !slides.includes(page));
    if (left.length === 0) {
      this.parts.editing.refuse("lastPage", detail);
      return false;
    }

    this.owner.state.gesture += 1;
    const after = all.indexOf(slides[slides.length - 1]) + 1;
    slides.forEach((slide) => {
      this.owner.history.perform(this.removeSlideStep(slide));
    });
    this.objectGestures.caretInto(all[after] ?? left[left.length - 1]);
    return true;
  };

  /// The index of the slide a gesture without one takes; null for none.
  readonly currentSlide = () => {
    const slide = this.slidesOf({})[0];
    return slide === undefined ? null : this.model.pages().indexOf(slide);
  };

  /// Puts the @p page -th slide, else `gesturePage`, at @p index among the
  /// slides, counted after the move, or @p by places from where it is. Those of
  /// a list land together, and the place is the first one's.
  readonly moveSlide = (request: MoveSlideRequest) => {
    const detail: Refusal = {
      page: lowest(request),
      index: request.index ?? null,
    };
    const by = request.by ?? null;
    if (by !== null) {
      detail.by = by;
    }
    if (!this.objectGestures.structureAllowed(detail)) {
      return false;
    }
    const slides = this.slidesOf(request);
    const all = this.model.pages();
    const index = by === null ? request.index : all.indexOf(slides[0]) + by;
    if (
      slides.length === 0 ||
      (by !== null && detail.index !== null) ||
      typeof index !== "number" ||
      index < 0 ||
      index > all.length - slides.length ||
      index !== Math.floor(index)
    ) {
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }
    const target = moved(
      all,
      slides.map((slide) => all.indexOf(slide)),
      index,
    );
    if (target.every((page, i) => page === all[i])) {
      return true;
    }

    this.owner.state.gesture += 1;
    // last first, so each lands in front of the one that follows it
    [...slides].reverse().forEach((slide) => {
      const pages = this.model.pages();
      const next = target[target.indexOf(slide) + 1];
      const others = pages.filter((page) => page !== slide);
      const to = next === undefined ? others.length : others.indexOf(next);
      if (pages.indexOf(slide) !== to) {
        this.owner.history.perform(this.moveSlideStep(slide, to));
      }
    });
    const slide = slides[0];
    // under a single-page layout, the slide becomes the one shown
    if (this.parts.chunks !== undefined) {
      this.parts.chunks.show(slide);
    }
    this.context.port.reveal(slide, { block: "nearest" });
    // the next gesture is the same slide's, also where it has no text
    window.getSelection()!.collapse(slide, 0);
    this.objectGestures.caretInto(slide);
    return true;
  };

  /// A text box on the @p page -th page, else `gesturePage`, at @p x and @p y
  /// and @p width by @p height, each a CSS length in a fixed unit; without any
  /// of the four, `defaultBox`.
  readonly insertTextBox = (request: InsertTextBoxRequest) => {
    const detail = { page: request.page ?? null };
    if (!this.objectGestures.structureAllowed(detail)) {
      return false;
    }
    const page =
      detail.page === null
        ? this.objectGestures.gesturePage()
        : this.model.pages()[detail.page];
    const template = this.context.find("template.odr-text-box-template");
    const placed = (["x", "y", "width", "height"] as const).some(
      (key) => (request[key] ?? null) !== null,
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
      this.parts.editing.refuse("unsupportedEdit", detail);
      return false;
    }

    this.owner.state.gesture += 1;
    this.objectGestures.caretInto(
      this.owner.history.perform(this.insertTextBoxStep(page, box as Box))
        .frame,
    );
    return true;
  };
}
