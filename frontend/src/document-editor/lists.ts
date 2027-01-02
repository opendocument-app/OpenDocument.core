// Lists: what is in one, as the core sees it, and their labels and numbers.

import type { ListNumberFormat, ListType } from "../../page-api";
import { isListBox, paragraphBeside, runsOf, shellCopy } from "./model.ts";
import { Counter, isOrdered } from "./numbering.ts";
import type { ListLevel } from "./numbering.ts";
import type { Undo } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// How an item is counted, its `data-odr-count`.
export interface ListCount extends ListLevel {
  counter: string;
  level: number;
  restart?: boolean;
  /// The levels above its own.
  above?: ListLevel[];
}

/// What a top-level list is, its `data-odr-list`.
export interface ListDefinition {
  style: string;
  levels: ListLevel[];
  /// Lists of one family share their labels and numbering.
  family?: string;
  /// False where no item of it can restart.
  restarts?: boolean;
  headings?: boolean;
  /// The rest is of a list the page made.
  counter?: string;
  indent?: string;
  /// The list made of a default, which a redo makes again.
  made?: ListDefinition;
}

/// The `list` of a `setParagraphList`.
export interface ParagraphList {
  type: ListType;
  level: number;
  style?: string;
  indent?: string;
}

/// The `label` of a `setListLabel`, and what a level without a marker shows.
export type LevelLabel =
  | { format: ListNumberFormat | "none"; bullet?: undefined }
  | { bullet: string; format?: undefined };

/// The item @p paragraph opens, which an edit splits or merges with it;
/// null where it opens none or the core keeps its marker.
export function itemOf(paragraph: Element) {
  const item = paragraph.parentElement;
  return item !== null &&
    item.classList.contains("odr-list-item") &&
    item.hasAttribute("data-odr-count")
    ? item
    : null;
}

export const counts = new WeakMap<Element, ListCount>();

export function countOf(item: Element) {
  if (!counts.has(item)) {
    counts.set(item, JSON.parse(item.getAttribute("data-odr-count")!));
  }
  return counts.get(item)!;
}

export function isList(element: Element | null): element is HTMLDivElement {
  return isListBox(element) && element.classList.contains("odr-list");
}

export function isItem(element: Element | null): element is HTMLDivElement {
  return isListBox(element) && element.classList.contains("odr-list-item");
}

/// The outermost list @p element is in, null where it is in none.
export function topListOf(element: Element) {
  let top: HTMLDivElement | null = null;
  for (let at = element.parentElement; isListBox(at); at = at.parentElement) {
    if (isList(at)) {
      top = at;
    }
  }
  return top;
}

/// How deep the list @p element is in sits, from 0.
export function depthOf(element: Element) {
  let depth = -1;
  for (let at = element.parentElement; isListBox(at); at = at.parentElement) {
    if (isList(at)) {
      depth += 1;
    }
  }
  return depth;
}

export const definitions = new WeakMap<Element, ListDefinition>();

/// The style and levels of the top-level list @p list, as `data-odr-list`
/// states them; null for anything else.
export function definitionOf(list: Element | null) {
  if (!isList(list) || !list.hasAttribute("data-odr-list")) {
    return null;
  }
  if (!definitions.has(list)) {
    definitions.set(list, JSON.parse(list.getAttribute("data-odr-list")!));
  }
  return definitions.get(list)!;
}

export function styleNameOf(list: Element | null) {
  const definition = definitionOf(list);
  return definition === null ? null : definition.style;
}

/// The list @p paragraph is an item of, as `setParagraphList` spells it;
/// null where it is in none or the core keeps its marker.
export function listOf(paragraph: Element): ParagraphList | null {
  const item = itemOf(paragraph);
  if (item === null) {
    return null;
  }
  const count = countOf(item);
  const result: ParagraphList = {
    type: isOrdered(count.format) ? "ordered" : "unordered",
    level: depthOf(paragraph),
  };
  // a list the page made has a style the core names on its own
  const style = styleNameOf(topListOf(paragraph));
  if (style !== null && !style.includes(":")) {
    result.style = style;
  }
  return result;
}

/// Whether @p paragraph is an item that holds nothing.
export function isBare(paragraph: HTMLElement) {
  return (
    paragraph !== null &&
    listOf(paragraph) !== null &&
    paragraph.querySelector("[data-odr-id]:not(x-s):not(.odr-stroke)") ===
      null &&
    runsOf(paragraph).every((run) => run.textContent === "")
  );
}

/// Whether @p definition marks @p type at @p level.
function marksAs(definition: ListDefinition, type: ListType, level: number) {
  const at = definition.levels[level];
  return at !== undefined && isOrdered(at.format) === (type === "ordered");
}

/// Whether a new item may join a list of @p definition at @p level: one that
/// shows a marker there and does not number headings.
function joinable(definition: ListDefinition, level: number) {
  const at = definition.levels[level];
  return (
    at.format !== "none" && at.label !== "" && definition.headings !== true
  );
}

/// The deepest level @p paragraph may take in a list of @p style, as the
/// core allows: one below the item before it.
export function deepestFor(paragraph: Element, style: string | null) {
  const before = paragraphBeside(paragraph, -1, false);
  if (
    before === null ||
    itemOf(before) === null ||
    styleNameOf(topListOf(before)) !== style
  ) {
    return 0;
  }
  return depthOf(before) + 1;
}

/// What the levels of the list of the item @p paragraph are moved in by;
/// undefined where that is not known.
export function shiftOf(paragraph: Element) {
  const definition = definitionOf(topListOf(paragraph));
  return definition === null ? undefined : definition.indent;
}

/// The paragraphs of the list @p paragraph is in, top to bottom: what a
/// list button on a collapsed caret switches.
export function paragraphsOfList(paragraph: Element) {
  const top = topListOf(paragraph)!;
  return Array.from(
    top.querySelectorAll<HTMLElement>("x-p[data-odr-id]"),
  ).filter((each) => isItem(each.parentElement) && topListOf(each) === top);
}

export function itemCounted(
  element: Element | null,
): element is HTMLDivElement {
  return isItem(element) && element.hasAttribute("data-odr-count");
}

export function restarts(element: Element | null): element is HTMLDivElement {
  return itemCounted(element) && countOf(element).restart === true;
}

/// The number the item @p paragraph opens starts its numbering at, null
/// where it counts on, as `setListStart` spells it; undefined where it is
/// in no list.
export function listStartOf(paragraph: Element): number | null | undefined {
  const item = itemOf(paragraph);
  if (item === null) {
    return undefined;
  }
  const count = countOf(item);
  return restarts(item) && isOrdered(count.format) ? count.start : null;
}

/// How the level of the item @p paragraph opens marks it, as
/// `setListLabel` spells it; undefined where it is in no list.
export function listLabelOf(paragraph: Element): LevelLabel | undefined {
  const item = itemOf(paragraph);
  if (item === null) {
    return undefined;
  }
  const count = countOf(item);
  return count.format === "bullet"
    ? { bullet: count.label }
    : { format: count.format };
}

export class Lists extends Part<DocumentEditor> {
  // whether a gesture is under way, and whether a step of it asked for markers
  private held = false;
  private due = false;

  /// Writes every list marker again: once a gesture under way ends, as each of
  /// its steps may ask for it.
  renumber() {
    if (this.held) {
      this.due = true;
    } else {
      this.writeMarkers();
    }
  }

  /// Has `renumber` wait for `settle`.
  hold() {
    this.held = true;
  }

  /// Writes the markers a gesture left to its end.
  settle() {
    this.held = false;
    this.writeDue();
  }

  /// Writes the markers asked for so far, for a caret about to be placed:
  /// WebKit moves one at an item's start into a marker written later.
  writeDue() {
    if (this.due) {
      this.due = false;
      this.writeMarkers();
    }
  }

  /// Counts as the core does: an item that holds a paragraph of its own
  /// advances the counter it names.
  private writeMarkers() {
    const counters: Record<string, Counter> = {};
    const items = this.owner.model
      .modelRoot()
      .querySelectorAll("div.odr-list-item[data-odr-count]");
    for (const item of items) {
      const paragraph = item.firstElementChild;
      if (paragraph?.tagName !== "X-P") {
        continue;
      }
      const count = countOf(item);
      const counter = (counters[count.counter] ??= new Counter());
      if (count.restart) {
        counter.numbers[count.level] = null;
        counter.numbers.length = count.level + 1;
      }
      (count.above ?? []).forEach((level, at) => {
        counter.start(at, level);
      });
      const text = `${counter.advance(count.level, count)}\t`;
      const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
      if (marker !== null && marker.textContent !== text) {
        marker.textContent = text;
      }
    }
  }

  /// Puts @p tail, cut from @p paragraph, into an item of its own after the
  /// one @p paragraph opens, with what followed it there; answers how to
  /// take that back.
  splitItem(paragraph: HTMLElement, tail: HTMLElement): Undo | null {
    const item = itemOf(paragraph);
    if (item === null) {
      return null;
    }
    const copy = shellCopy(item, null);
    const count = { ...countOf(item) };
    delete count.restart;
    copy.setAttribute("data-odr-count", JSON.stringify(count));
    item.parentNode!.insertBefore(copy, item.nextSibling);
    const moved: Node[] = [];
    for (let node: Node | null = tail; node !== null;) {
      const next: Node | null = node.nextSibling;
      moved.push(node);
      copy.appendChild(node);
      node = next;
    }
    const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      tail.insertBefore(marker.cloneNode(true), tail.firstChild);
    }
    this.renumber();
    return () => {
      if (marker !== null) {
        tail.removeChild(tail.firstChild!);
      }
      moved.forEach((node) => {
        item.appendChild(node);
      });
      copy.parentNode!.removeChild(copy);
      this.renumber();
    };
  }

  // the levels of the list style the core writes where no neighbour has one,
  // as `default_list_style` and `default_numbering` do
  private defaultDefinition(type: ListType): ListDefinition {
    const stated = this.context.root.getAttribute("data-odr-list-defaults");
    const defaults =
      stated === null
        ? {
            numbers: ["decimal", "letter_lower", "roman_lower"],
            bullets: ["•", "◦", "▪"],
          }
        : JSON.parse(stated);
    const levels: ListLevel[] = [];
    for (let level = 0; level < 9; ++level) {
      levels.push(
        type === "ordered"
          ? {
              format: defaults.numbers[level % defaults.numbers.length],
              label: `\u0001${String.fromCharCode(level + 1)}.`,
              start: 1,
            }
          : {
              format: "bullet",
              label: defaults.bullets[level % defaults.bullets.length],
              start: 1,
            },
      );
    }
    return { style: `default:${type}`, levels };
  }

  // the file keeps a list style also after its last list is gone
  private readonly styles = new Map<string, ListDefinition>();

  /// Notes the list styles the document comes with.
  noteStyles() {
    this.owner.model
      .modelRoot()
      .querySelectorAll("div.odr-list[data-odr-list]")
      .forEach((list) => this.noteStyle(list));
  }

  noteStyle(list: Element) {
    const definition = definitionOf(list);
    if (definition !== null) {
      this.styles.set(definition.style, definition);
    }
  }

  /// The definition @p paragraph takes for @p list, as the core picks a
  /// style: the one stated, else its own list's of the kind, else a joinable
  /// neighbour's, else the default.
  definitionFor(
    paragraph: Element,
    list: ParagraphList,
  ): ListDefinition | null {
    const candidates = [paragraph, paragraphBeside(paragraph, -1, false)];
    candidates.push(paragraphBeside(paragraph, 1, false));
    for (let i = 0; i < candidates.length; ++i) {
      const near = candidates[i];
      const definition =
        near !== null && itemOf(near) !== null
          ? definitionOf(topListOf(near))
          : null;
      if (definition === null) {
        continue;
      }
      if (
        list.style !== undefined
          ? definition.style === list.style
          : marksAs(definition, list.type, list.level) &&
            (i === 0 || joinable(definition, list.level))
      ) {
        return definition;
      }
    }
    if (list.style === undefined) {
      return this.defaultDefinition(list.type);
    }
    const named = Array.from(
      this.owner.model
        .modelRoot()
        .querySelectorAll("div.odr-list[data-odr-list]"),
    ).find((each) => styleNameOf(each) === list.style);
    return named === undefined
      ? (this.styles.get(list.style) ?? null)
      : definitionOf(named);
  }
}
