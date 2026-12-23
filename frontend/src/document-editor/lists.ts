// Lists: their labels and numbers, counted as the core does, and the changes
// of what is in one.

import {
  modelRoot,
  idOf,
  runsOf,
  shellCopy,
  isListBox,
  paragraphBeside,
  putBack,
  indentOf,
  offers,
  centimetres,
} from "./model.ts";
import type { ElementId, ListNumberFormat, ListType } from "../../page-api";
import type { Op } from "../odr.ts";
import { perform } from "./session.ts";
import { setParagraphStyle, continuations } from "./steps.ts";
import type { Step, Undo } from "./steps.ts";

export type LevelFormat = ListNumberFormat | "bullet" | "none";

/// How a level of a list is marked.
export interface ListLevel {
  format: LevelFormat;
  label: string;
  start: number;
}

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

// ------------------------------------------------------------------ lists

/// The item @p paragraph opens, which an edit splits or merges with it;
/// null where it opens none or the core keeps its marker.
function itemOf(paragraph: Element) {
  const item = paragraph.parentElement;
  return item !== null &&
    item.classList.contains("odr-list-item") &&
    item.hasAttribute("data-odr-count")
    ? item
    : null;
}

const counts = new WeakMap<Element, ListCount>();

function countOf(item: Element) {
  if (!counts.has(item)) {
    counts.set(item, JSON.parse(item.getAttribute("data-odr-count")!));
  }
  return counts.get(item)!;
}

/// `format_list_number` of `common/list_numbering.cpp`.
function formatNumber(format: LevelFormat, number: number) {
  const letters = function (base: number) {
    let result = "";
    for (let n = number; n > 0; n = Math.floor((n - 1) / 26)) {
      result = String.fromCharCode(base + ((n - 1) % 26)) + result;
    }
    return result;
  };
  const roman = function () {
    if (number === 0 || number > 3999) {
      return String(number);
    }
    const values = [1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1];
    const symbols = "M CM D CD C XC L XL X IX V IV I".split(" ");
    let result = "";
    for (let i = 0, n = number; i < values.length; ++i) {
      for (; n >= values[i]; n -= values[i]) {
        result += symbols[i];
      }
    }
    return result;
  };
  switch (format) {
    case "decimal":
      return String(number);
    case "decimal_zero":
      return (number < 10 ? "0" : "") + number;
    case "letter_lower":
      return letters(97);
    case "letter_upper":
      return letters(65);
    case "roman_lower":
      return roman().toLowerCase();
    case "roman_upper":
      return roman();
    default:
      return "";
  }
}

/// `ListCounter` of `common/list_numbering.cpp`: the counters of one list,
/// by level.
class Counter {
  numbers: (number | null)[] = [];
  formats: LevelFormat[] = [];

  advance(level: number, definition: ListLevel) {
    const current = this.numbers[level];
    this.numbers[level] = current == null ? definition.start : current + 1;
    this.formats[level] = definition.format;
    this.numbers.length = level + 1;
    if (definition.format === "bullet") {
      return definition.label;
    }
    const label = definition.label;
    let result = "";
    for (let i = 0; i < label.length;) {
      let placeholder = 0;
      if (i + 1 < label.length) {
        if (label[i] === "%" && label[i + 1] >= "1" && label[i + 1] <= "9") {
          placeholder = Number(label[i + 1]);
        } else if (label[i] === "\u0001") {
          placeholder = label.charCodeAt(i + 1);
        }
      }
      if (placeholder === 0) {
        result += label[i++];
        continue;
      }
      if (placeholder - 1 < this.numbers.length) {
        const number = this.numbers[placeholder - 1];
        result += formatNumber(
          this.formats[placeholder - 1] || "decimal",
          number == null ? 1 : number,
        );
      }
      i += 2;
    }
    return result;
  }
  start(level: number, definition: ListLevel) {
    if (this.numbers[level] == null) {
      this.numbers[level] = definition.start;
      this.formats[level] = definition.format;
    }
  }
}

/// Writes every list marker again, counted as the core counts: an item
/// that holds a paragraph of its own advances the counter it names.
export function renumber() {
  const counters: Record<string, Counter> = {};
  const items = modelRoot().querySelectorAll(
    "div.odr-list-item[data-odr-count]",
  );
  for (let i = 0; i < items.length; ++i) {
    const paragraph = items[i].firstElementChild;
    if (paragraph === null || paragraph.tagName !== "X-P") {
      continue;
    }
    const count = countOf(items[i]);
    let counter = counters[count.counter];
    if (counter === undefined) {
      counter = counters[count.counter] = new Counter();
    }
    if (count.restart) {
      counter.numbers[count.level] = null;
      counter.numbers.length = count.level + 1;
    }
    (count.above || []).forEach((level, at) => {
      counter.start(at, level);
    });
    const text = counter.advance(count.level, count);
    const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      marker.textContent = `${text}\t`;
    }
  }
}

/// Puts @p tail, cut from @p paragraph, into an item of its own after the
/// one @p paragraph opens, with what followed it there; answers how to
/// take that back.
export function splitItem(
  paragraph: HTMLElement,
  tail: HTMLElement,
): Undo | null {
  const item = itemOf(paragraph);
  if (item === null) {
    return null;
  }
  const copy = shellCopy(item, null);
  const count = Object.assign({}, countOf(item));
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
  renumber();
  return function () {
    if (marker !== null) {
      tail.removeChild(tail.firstChild!);
    }
    moved.forEach((node) => {
      item.appendChild(node);
    });
    copy.parentNode!.removeChild(copy);
    renumber();
  };
}

// ----------------------------------------------------------- list changes

function isList(element: Element | null): element is HTMLDivElement {
  return isListBox(element) && element.classList.contains("odr-list");
}

function isItem(element: Element | null): element is HTMLDivElement {
  return isListBox(element) && element.classList.contains("odr-list-item");
}

export function isOrdered(format: LevelFormat) {
  return format !== "bullet" && format !== "none";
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
function depthOf(element: Element) {
  let depth = -1;
  for (let at = element.parentElement; isListBox(at); at = at.parentElement) {
    if (isList(at)) {
      depth += 1;
    }
  }
  return depth;
}

const definitions = new WeakMap<Element, ListDefinition>();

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
  if (style !== null && style.indexOf(":") === -1) {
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

// the levels of the list style the core writes where no neighbour has one,
// as `default_list_style` and `default_numbering` do
function defaultDefinition(type: ListType): ListDefinition {
  const stated = document.body.getAttribute("data-odr-list-defaults");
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

/// Whether @p definition marks @p type at @p level.
function marks(definition: ListDefinition, type: ListType, level: number) {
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

/// The definition @p paragraph takes for @p list, as the core picks a
/// style: the one stated, else its own list's of the kind, else a joinable
/// neighbour's, else the default.
export function definitionFor(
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
        : marks(definition, list.type, list.level) &&
          (i === 0 || joinable(definition, list.level))
    ) {
      return definition;
    }
  }
  if (list.style === undefined) {
    return defaultDefinition(list.type);
  }
  const named = Array.from(
    modelRoot().querySelectorAll("div.odr-list[data-odr-list]"),
  ).find((each) => styleNameOf(each) === list.style);
  return named === undefined ? null : definitionOf(named);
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

// the moves of the list change being made, each with how to take it back
let listLog: Undo[] | null = null;
// the lists the page made, each counting on its own
let newLists = 0;

function place(node: Node, parent: Node, before: Node | null) {
  const from = node.parentNode;
  const at = node.nextSibling;
  parent.insertBefore(node, before);
  listLog!.push(() => {
    if (from === null) {
      node.parentNode!.removeChild(node);
    } else {
      putBack(from, node, at);
    }
  });
}

function drop(node: Node) {
  const from = node.parentNode!;
  const at = node.nextSibling;
  from.removeChild(node);
  listLog!.push(() => {
    putBack(from, node, at);
  });
}

function setCount(item: Element, count: ListCount) {
  const before = item.getAttribute("data-odr-count");
  item.setAttribute("data-odr-count", JSON.stringify(count));
  counts.delete(item);
  listLog!.push(() => {
    item.setAttribute("data-odr-count", before!);
    counts.delete(item);
  });
}

/// Puts @p fields over the count of @p item; a `restart` of false takes
/// the restart away.
function updateCount(item: Element, fields: Partial<ListCount>) {
  const count = Object.assign({}, countOf(item), fields);
  if (count.restart === false) {
    delete count.restart;
  }
  setCount(item, count);
}

function setDefinition(list: Element, definition: ListDefinition) {
  const before = list.getAttribute("data-odr-list");
  list.setAttribute("data-odr-list", JSON.stringify(definition));
  definitions.delete(list);
  listLog!.push(() => {
    list.setAttribute("data-odr-list", before!);
    definitions.delete(list);
  });
}

/// Moves what follows @p after in @p box into a copy of it after it, and
/// answers the copy.
function cutAfter(box: Element, after: Node) {
  const copy = shellCopy(box, null);
  place(copy, box.parentNode!, box.nextSibling);
  for (let node = after.nextSibling; node !== null;) {
    const next: ChildNode | null = node.nextSibling;
    place(node, copy, null);
    node = next;
  }
  return copy;
}

/// Takes @p paragraph out of every list around it, as the core does: the
/// items and lists it leaves are cut around it.
function leave(paragraph: HTMLElement) {
  while (isItem(paragraph.parentElement)) {
    const item = paragraph.parentElement!;
    const list = item.parentElement!;
    const itemEmptied = item.firstElementChild === paragraph;
    const listEmptied = itemEmptied && list.firstElementChild === item;
    if (paragraph.nextElementSibling !== null) {
      const rest = cutAfter(item, paragraph);
      if (rest.hasAttribute("data-odr-count")) {
        const count = Object.assign({}, countOf(item));
        delete count.restart;
        setCount(rest, count);
      }
    }
    if (item.nextElementSibling !== null) {
      const after = cutAfter(list, item);
      // a restart stays with the numbering
      const next = after.firstElementChild;
      if (itemEmptied && restarts(item) && itemCounted(next)) {
        updateCount(next, { restart: true, start: countOf(item).start });
      }
    }
    place(paragraph, list.parentNode!, list.nextSibling);
    if (itemEmptied) {
      drop(item);
    }
    if (listEmptied) {
      drop(list);
    }
  }
  const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
  if (marker !== null) {
    drop(marker);
  }
}

function newBox(className: string, role: string) {
  const box = document.createElement("div");
  box.className = className;
  box.setAttribute("role", role);
  return box;
}

/// The counter the items of @p top count on.
function counterOf(top: Element, definition: ListDefinition) {
  const item = top.querySelector("div.odr-list-item[data-odr-count]");
  return item !== null ? countOf(item).counter : definition.counter!;
}

/// Puts @p paragraph, in no list, into an item at @p level of the list of
/// @p definition before it, else the one after it, else a new one.
function join(
  paragraph: HTMLElement,
  definition: ListDefinition,
  level: number,
) {
  const previous = paragraph.previousElementSibling;
  const next = paragraph.nextElementSibling;
  const item = newBox("odr-list-item", "listitem");
  let top: Element;
  let restart: number | null = null;
  if (
    level === 0 &&
    styleNameOf(previous) !== definition.style &&
    styleNameOf(next) === definition.style
  ) {
    top = next!;
    const first = next!.firstElementChild;
    if (restarts(first)) {
      restart = countOf(first).start;
      updateCount(first, {
        restart: false,
        start: definition.levels[0].start,
      });
    }
    place(item, next!, first);
  } else {
    let list = previous as HTMLElement;
    if (styleNameOf(previous) !== definition.style) {
      list = newBox("odr-list", "list");
      // a redo makes the same list again, which the steps after it join
      let own = definition.made;
      if (own === undefined) {
        own = Object.assign({}, definition);
        own.counter = `new:${++newLists}`;
        // a list made afresh has a style of its own, as the core writes it
        if (own.style.indexOf(":") !== -1) {
          own.style = own.counter;
        }
        if (definition.style.indexOf("default:") === 0) {
          definition.made = own;
        }
      }
      list.setAttribute("data-odr-list", JSON.stringify(own));
      if (own.indent !== undefined) {
        list.style.marginLeft = own.indent;
      }
      place(list, paragraph.parentNode!, paragraph);
      restart = definition.levels[0].start;
    }
    top = list;
    for (let depth = 0; depth < level; ++depth) {
      const last = list.lastElementChild!;
      let sub = last.lastElementChild as HTMLElement | null;
      if (!isList(sub)) {
        sub = newBox("odr-list", "list");
        place(sub, last, null);
      }
      list = sub;
    }
    place(item, list, null);
  }
  const count = Object.assign({}, definition.levels[level]) as ListCount;
  count.counter = counterOf(top, definitionOf(top)!);
  count.level = level;
  if (level > 0) {
    count.above = definition.levels.slice(0, level);
  }
  if (restart !== null) {
    count.restart = true;
    count.start = restart;
  }
  setCount(item, count);
  place(paragraph, item, null);
  const marker = document.createElement("x-s");
  marker.className = "odr-list-marker";
  place(marker, paragraph, paragraph.firstChild);

  // a list after it that counts on joins, as the core joins one that
  // continues the numbering or, in a docx, has the same `w:numId`
  const following = top.nextElementSibling;
  if (
    styleNameOf(following) === definition.style &&
    counterOf(following!, definitionOf(following)!) === count.counter
  ) {
    joinLists(top, following!);
  }
}

/// Moves the items of @p next, the list right after @p list, into it and
/// takes it away; an item with no paragraph of its own goes into the item
/// before it.
function joinLists(list: Element, next: Element) {
  for (let item = next.firstElementChild; item !== null;) {
    const following: Element | null = item.nextElementSibling;
    const last = list.lastElementChild;
    const first = item.firstElementChild;
    if (isItem(last) && isList(first)) {
      for (let child: Element | null = first; child !== null;) {
        const sibling: Element | null = child.nextElementSibling;
        const tail = last.lastElementChild;
        if (child === first && isList(tail)) {
          joinLists(tail, child);
        } else {
          place(child, last, null);
        }
        child = sibling;
      }
      drop(item);
    } else {
      place(item, list, null);
    }
    item = following;
  }
  drop(next);
}

/// Puts @p paragraph into @p list, `{type, level, style, indent}` as the wire
/// has it, or out of its list where that is null; null where the core would
/// refuse. A list made for it is moved in by `indent`.
export function setParagraphList(
  paragraph: HTMLElement,
  list: ParagraphList | null,
): Step | null {
  let definition: ListDefinition | null = null;
  let wire: ParagraphList | null = null;
  if (list !== null) {
    definition = definitionFor(paragraph, list);
    if (
      definition === null ||
      definition.levels[list.level] === undefined ||
      (list.level > 0 && deepestFor(paragraph, definition.style) < list.level)
    ) {
      return null;
    }
    wire = { type: list.type, level: list.level };
    if (definition.style.indexOf(":") === -1) {
      wire.style = definition.style;
    } else if (list.indent !== undefined) {
      wire.indent = list.indent;
    }
    if (definition.style === `default:${list.type}`) {
      definition.indent = list.indent;
    }
  }
  const from = listOf(paragraph);
  if (from !== null && from.style === undefined) {
    const indent = shiftOf(paragraph);
    if (indent !== undefined) {
      from.indent = indent;
    }
  }
  let log: Undo[] = [];
  return {
    ops: [
      {
        op: "setParagraphList",
        id: idOf(paragraph),
        from,
        list: wire,
      },
    ],
    apply() {
      listLog = [];
      leave(paragraph);
      if (definition !== null) {
        join(paragraph, definition, list!.level);
      }
      log = listLog;
      listLog = null;
      renumber();
    },
    revert() {
      for (let i = log.length - 1; i >= 0; --i) {
        log[i]();
      }
      renumber();
    },
  };
}

/// What the levels of the list of the item @p paragraph are moved in by;
/// undefined where that is not known.
function shiftOf(paragraph: Element) {
  const definition = definitionOf(topListOf(paragraph));
  return definition === null ? undefined : definition.indent;
}

/// Puts @p paragraph into @p list for a gesture. A new list stands where the
/// paragraph or the list it was in stood; in a text document the paragraph
/// loses its own indents, which would win over the level's.
export function enterList(paragraph: HTMLElement, list: ParagraphList) {
  const enters = !isItem(paragraph.parentElement);
  const loses =
    enters &&
    offers("data-odr-formats", "indent") &&
    paragraph.closest("[data-odr-page]") === null;
  const into = Object.assign({}, list);
  if (!enters) {
    into.indent = shiftOf(paragraph);
  } else if (loses && indentOf(paragraph) !== 0) {
    into.indent = centimetres(indentOf(paragraph));
  }
  const step = setParagraphList(paragraph, into);
  if (loses && step !== null) {
    perform(setParagraphStyle(paragraph, { indent: null, firstLine: null }));
  }
  perform(step);
}

/// The paragraphs of the list @p paragraph is in, top to bottom: what a
/// list button on a collapsed caret switches.
export function paragraphsOfList(paragraph: Element) {
  const top = topListOf(paragraph)!;
  return Array.from(
    top.querySelectorAll<HTMLElement>("x-p[data-odr-id]"),
  ).filter((each) => isItem(each.parentElement) && topListOf(each) === top);
}

function itemCounted(element: Element | null): element is HTMLDivElement {
  return isItem(element) && element.hasAttribute("data-odr-count");
}

function restarts(element: Element | null): element is HTMLDivElement {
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

/// The nearest top-level list before @p top that numbers its first level,
/// one that counts with it if there is any, null where there is none.
function numberedBefore(top: Element) {
  let found: Element | null = null;
  let shared: Element | null = null;
  const family = definitionOf(top)!.family;
  const own = Array.from(top.children).find(itemCounted);
  const counter = own === undefined ? undefined : countOf(own).counter;
  const lists = modelRoot().querySelectorAll("div.odr-list[data-odr-list]");
  for (let i = 0; i < lists.length && lists[i] !== top; ++i) {
    const first = definitionOf(lists[i])!.levels[0];
    if (first !== undefined && isOrdered(first.format)) {
      found = lists[i];
      if (
        family !== undefined
          ? definitionOf(found)!.family === family
          : Array.from(found.children).some(
              (item) => itemCounted(item) && countOf(item).counter === counter,
            )
      ) {
        shared = found;
      }
    }
  }
  return shared || found;
}

/// Makes the items from @p item on that count with it, and their lists,
/// count on after the list @p numbered, in its style.
function continueAfter(item: Element, numbered: Element) {
  const definition = definitionOf(numbered)!;
  const last = Array.from(numbered.children).filter(itemCounted).pop()!;
  const counter = countOf(last).counter;
  const from = countOf(item).counter;
  const items = modelRoot().querySelectorAll(
    "div.odr-list-item[data-odr-count]",
  );
  let after = false;
  for (let i = 0; i < items.length; ++i) {
    after = after || items[i] === item;
    const count = countOf(items[i]);
    if (!after || count.counter !== from) {
      continue;
    }
    const adopted = Object.assign(
      {},
      definition.levels[count.level],
    ) as ListCount;
    adopted.counter = counter;
    adopted.level = count.level;
    if (count.level > 0) {
      adopted.above = definition.levels.slice(0, count.level);
    }
    if (items[i] !== item && count.restart) {
      adopted.restart = true;
      adopted.start = count.start;
    }
    setCount(items[i], adopted);
    const top = topListOf(items[i].firstElementChild || items[i]);
    if (top !== null && styleNameOf(top) !== definition.style) {
      setDefinition(top, definition);
    }
  }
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

/// @p level marked with @p label.
function relabelled<T extends ListLevel>(level: T, label: LevelLabel): T {
  return Object.assign(
    {},
    level,
    label.bullet !== undefined ? { label: label.bullet } : label,
  );
}

/// Marks the level of the item @p paragraph opens with @p label in every
/// list of its style, or of its family where the core states one; null
/// where the core would refuse.
export function setListLabel(
  paragraph: HTMLElement,
  label: LevelLabel,
): Step | null {
  const item = itemOf(paragraph);
  const top = topListOf(paragraph);
  const definition = definitionOf(top);
  const count = item === null ? null : countOf(item);
  if (
    definition === null ||
    count === null ||
    count.format === "none" ||
    (count.format === "bullet") !== (label.bullet !== undefined)
  ) {
    return null;
  }
  const level = count.level;
  const reaches = function (list: Element) {
    const each = definitionOf(list)!;
    return definition.family !== undefined
      ? each.family === definition.family
      : each.style === definition.style;
  };
  let log: Undo[] = [];
  return {
    ops: [
      {
        op: "setListLabel",
        id: idOf(paragraph),
        from: listLabelOf(paragraph),
        label,
      },
    ],
    apply() {
      listLog = [];
      // a pptx level may hold both kinds; the label is for its own
      const kind = function (at: ListLevel) {
        return isOrdered(at.format) === (label.bullet === undefined);
      };
      const lists = modelRoot().querySelectorAll("div.odr-list[data-odr-list]");
      Array.from(lists)
        .filter(reaches)
        .forEach((list) => {
          const own = Object.assign({}, definitionOf(list)!);
          if (kind(own.levels[level])) {
            own.levels = own.levels.slice();
            own.levels[level] = relabelled(own.levels[level], label);
            setDefinition(list, own);
          }
          const items = list.querySelectorAll(
            "div.odr-list-item[data-odr-count]",
          );
          items.forEach((each) => {
            const counted = countOf(each);
            if (counted.level === level) {
              if (kind(counted)) {
                setCount(each, relabelled(counted, label));
              }
            } else if (
              counted.level > level &&
              counted.above !== undefined &&
              kind(counted.above[level])
            ) {
              const above = counted.above.slice();
              above[level] = relabelled(above[level], label);
              updateCount(each, { above });
            }
          });
        });
      log = listLog;
      listLog = null;
      renumber();
    },
    revert() {
      for (let i = log.length - 1; i >= 0; --i) {
        log[i]();
      }
      renumber();
    },
  };
}

/// Starts the numbering at the item @p paragraph opens again at @p start,
/// or lets it count on where that is null; null where the core would
/// refuse.
export function setListStart(
  paragraph: HTMLElement,
  start: number | null,
): Step | null {
  const item = itemOf(paragraph);
  if (
    item === null ||
    depthOf(paragraph) !== 0 ||
    !isOrdered(countOf(item).format) ||
    definitionOf(topListOf(paragraph))!.restarts === false
  ) {
    return null;
  }
  let log: Undo[] = [];
  const op: Op = {
    op: "setListStart",
    id: idOf(paragraph),
    from: listStartOf(paragraph),
    start,
  };
  const top = topListOf(paragraph)!;
  if (
    start === null &&
    op.from !== null &&
    top.firstElementChild === item &&
    numberedBefore(top) !== null
  ) {
    continuations.add(op);
  }
  return {
    ops: [op],
    apply() {
      listLog = [];
      // a redo of the change before may have made it anew
      const item = itemOf(paragraph)!;
      const top = topListOf(paragraph)!;
      const levels = definitionOf(top)!.levels;
      if (start !== null) {
        updateCount(item, { restart: true, start });
      } else if (top.firstElementChild !== item) {
        updateCount(item, { restart: false, start: levels[0].start });
      } else {
        const numbered = numberedBefore(top);
        if (numbered !== null) {
          continueAfter(item, numbered);
          if (top.previousElementSibling === numbered) {
            joinLists(numbered, top);
          }
        }
      }
      log = listLog;
      listLog = null;
      renumber();
    },
    revert() {
      for (let i = log.length - 1; i >= 0; --i) {
        log[i]();
      }
      renumber();
    },
  };
}
