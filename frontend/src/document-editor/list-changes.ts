// The steps that change what is in a list, and how a list is numbered and
// labelled.

import type { Op } from "../odr.ts";
import { continuations } from "./inverse.ts";
import {
  countOf,
  counts,
  deepestFor,
  definitionOf,
  definitions,
  depthOf,
  isItem,
  isList,
  itemCounted,
  itemOf,
  listLabelOf,
  listOf,
  listStartOf,
  restarts,
  shiftOf,
  styleNameOf,
  topListOf,
} from "./lists.ts";
import type {
  LevelLabel,
  ListCount,
  ListDefinition,
  ParagraphList,
} from "./lists.ts";
import { idOf, putBack, shellCopy } from "./model.ts";
import { isOrdered } from "./numbering.ts";
import type { ListLevel } from "./numbering.ts";
import type { Step, Undo } from "./steps.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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

/// @p level marked with @p label.
function relabelled<T extends ListLevel>(level: T, label: LevelLabel): T {
  return {
    ...level,
    ...(label.bullet !== undefined ? { label: label.bullet } : label),
  };
}

/// Whether an item after @p item holds no paragraph of its own: joining lists
/// puts it into the one before it.
function takesInAfter(item: Element) {
  for (let next = item.nextElementSibling; next !== null;) {
    if (isList(next.firstElementChild)) {
      return true;
    }
    next = next.nextElementSibling;
  }
  return false;
}

/// Whether fewer nodes stand before @p node than after it.
function isNearerStart(node: Node) {
  let before = node.previousSibling;
  let after = node.nextSibling;
  while (before !== null && after !== null) {
    before = before.previousSibling;
    after = after.nextSibling;
  }
  return after !== null;
}

export class ListChanges extends Part<DocumentEditor> {
  // the moves of the list change being made, each with how to take it back
  private listLog: Undo[] | null = null;

  // the lists the page made, each counting on its own
  private newLists = 0;

  private place(node: Node, parent: Node, before: Node | null) {
    const from = node.parentNode;
    const at = node.nextSibling;
    parent.insertBefore(node, before);
    this.listLog!.push(() => {
      if (from === null) {
        node.parentNode!.removeChild(node);
      } else {
        putBack(from, node, at);
      }
    });
  }

  private drop(node: Node) {
    const from = node.parentNode!;
    const at = node.nextSibling;
    from.removeChild(node);
    this.listLog!.push(() => {
      putBack(from, node, at);
    });
  }

  private setCount(item: Element, count: ListCount) {
    const before = item.getAttribute("data-odr-count");
    item.setAttribute("data-odr-count", JSON.stringify(count));
    counts.delete(item);
    this.listLog!.push(() => {
      item.setAttribute("data-odr-count", before!);
      counts.delete(item);
    });
  }

  /// Puts @p fields over the count of @p item; a `restart` of false takes
  /// the restart away.
  private updateCount(item: Element, fields: Partial<ListCount>) {
    const count = { ...countOf(item), ...fields };
    if (count.restart === false) {
      delete count.restart;
    }
    this.setCount(item, count);
  }

  private setDefinition(list: Element, definition: ListDefinition) {
    const before = list.getAttribute("data-odr-list");
    list.setAttribute("data-odr-list", JSON.stringify(definition));
    definitions.delete(list);
    this.listLog!.push(() => {
      list.setAttribute("data-odr-list", before!);
      definitions.delete(list);
    });
  }

  /// Moves the nodes from @p first up to @p end into @p parent, at its end.
  private placeAll(first: Node | null, end: Node | null, parent: Node) {
    for (let node = first; node !== end;) {
      const next: Node | null = node!.nextSibling;
      this.place(node!, parent, null);
      node = next;
    }
  }

  /// Moves what follows @p after in @p box into a copy of it after it, and
  /// answers the copy.
  private cutAfter(box: Element, after: Node) {
    const copy = shellCopy(box, null);
    this.place(copy, box.parentNode!, box.nextSibling);
    this.placeAll(after.nextSibling, null, copy);
    return copy;
  }

  /// Cuts @p list after its item @p item, moving the fewer items, and answers
  /// the two parts. One that starts a page stays the first part.
  private cutList(list: HTMLElement, item: Element) {
    if (list.hasAttribute("data-odr-flow-break") || !isNearerStart(item)) {
      return { head: list, tail: this.cutAfter(list, item) as HTMLElement };
    }
    const head = shellCopy(list, null);
    this.place(head, list.parentNode!, list);
    this.placeAll(list.firstChild, item.nextSibling, head);
    return { head, tail: list };
  }

  /// Leaves the restart of @p item, which goes, to @p next: it stays with the
  /// numbering.
  private passRestart(item: Element, next: Element | null) {
    if (restarts(item) && itemCounted(next)) {
      this.updateCount(next, { restart: true, start: countOf(item).start });
    }
  }

  /// Takes what follows @p paragraph in its item @p item into an item of its
  /// own after it.
  private splitRest(item: Element, paragraph: Element) {
    if (paragraph.nextElementSibling === null) {
      return;
    }
    const rest = this.cutAfter(item, paragraph);
    if (rest.hasAttribute("data-odr-count")) {
      const count = { ...countOf(item) };
      delete count.restart;
      this.setCount(rest, count);
    }
  }

  /// Takes @p paragraph out of every list around it, as the core does: the
  /// items and lists it leaves are cut around it.
  private leave(paragraph: HTMLElement) {
    while (isItem(paragraph.parentElement)) {
      const item = paragraph.parentElement;
      let list = item.parentElement!;
      const itemEmptied = item.firstElementChild === paragraph;
      const listEmptied = itemEmptied && list.firstElementChild === item;
      this.splitRest(item, paragraph);
      if (item.nextElementSibling !== null) {
        const parts = this.cutList(list, item);
        list = parts.head;
        if (itemEmptied) {
          this.passRestart(item, parts.tail.firstElementChild);
        }
      }
      this.place(paragraph, list.parentNode!, list.nextSibling);
      if (itemEmptied) {
        this.drop(item);
      }
      if (listEmptied) {
        this.drop(list);
      }
    }
    this.dropMarker(paragraph);
  }

  private dropMarker(paragraph: Element) {
    const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      this.drop(marker);
    }
  }

  /// What `leave` and `join` come to where @p paragraph goes one level down or
  /// up in its list, without cutting that in two: moving a list costs as much
  /// as all it holds. False, with nothing done, where it is not that simple.
  private shift(
    paragraph: HTMLElement,
    definition: ListDefinition,
    level: number,
  ) {
    const item = itemOf(paragraph);
    const top = topListOf(paragraph);
    if (
      item === null ||
      top === null ||
      item.firstElementChild !== paragraph ||
      styleNameOf(top) !== definition.style ||
      styleNameOf(top.nextElementSibling) === definition.style
    ) {
      return false;
    }
    const list = item.parentElement!;
    const counter = counterOf(top, definitionOf(top)!);
    const countsAlong = (each: Element | null) =>
      each === null || (itemCounted(each) && countOf(each).counter === counter);
    // each list around it ends its item, and counts as one
    let outer: Element = item;
    for (; outer.parentElement !== top; outer = outer.parentElement!) {
      if (
        isList(outer) ? outer.nextElementSibling !== null : takesInAfter(outer)
      ) {
        return false;
      }
    }
    if (takesInAfter(outer)) {
      return false;
    }
    if (
      ![item, item.nextElementSibling, outer, outer.nextElementSibling].every(
        countsAlong,
      )
    ) {
      return false;
    }

    const depth = depthOf(paragraph);
    const previous = item.previousElementSibling;
    const parent = list.parentElement;
    const moved = newBox("odr-list-item", "listitem");
    if (level === depth + 1 && isItem(previous)) {
      this.splitRest(item, paragraph);
      const next = item.nextElementSibling;
      this.passRestart(item, next);
      let sub = previous.lastElementChild;
      if (!isList(sub)) {
        sub = newBox("odr-list", "list");
        this.place(sub, previous, null);
      }
      this.place(moved, sub!, null);
      this.fill(moved, paragraph, definition, level, counter, null);
      this.drop(item);
      if (next !== null && isList(next.firstElementChild)) {
        this.joinItem(previous, next);
      }
      return true;
    }
    if (
      level === depth - 1 &&
      isItem(parent) &&
      list.previousElementSibling !== null
    ) {
      this.splitRest(item, paragraph);
      const next = item.nextElementSibling;
      this.passRestart(item, next);
      this.place(moved, parent.parentElement!, parent.nextSibling);
      let head = list;
      if (next !== null) {
        const parts = this.cutList(list, item);
        head = parts.head;
        this.place(parts.tail, moved, null);
      }
      this.fill(moved, paragraph, definition, level, counter, null);
      this.drop(item);
      if (previous === null) {
        this.drop(head);
      }
      return true;
    }
    return false;
  }

  /// Puts @p paragraph first into @p item, a new one at @p level.
  private fill(
    item: Element,
    paragraph: HTMLElement,
    definition: ListDefinition,
    level: number,
    counter: string,
    restart: number | null,
  ) {
    const count = { ...definition.levels[level] } as ListCount;
    count.counter = counter;
    count.level = level;
    if (level > 0) {
      count.above = definition.levels.slice(0, level);
    }
    if (restart !== null) {
      count.restart = true;
      count.start = restart;
    }
    this.setCount(item, count);
    this.dropMarker(paragraph);
    this.place(paragraph, item, item.firstChild);
    const marker = document.createElement("x-s");
    marker.className = "odr-list-marker";
    // until it is numbered: an empty one would count as nothing in its line
    marker.textContent = "\t";
    this.place(marker, paragraph, paragraph.firstChild);
  }

  /// Puts @p paragraph, in no list, into an item at @p level of the list of
  /// @p definition before it, else the one after it, else a new one.
  private join(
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
        this.updateCount(first, {
          restart: false,
          start: definition.levels[0].start,
        });
      }
      this.place(item, next!, first);
    } else {
      let list = previous as HTMLElement;
      if (styleNameOf(previous) !== definition.style) {
        list = newBox("odr-list", "list");
        // a redo makes the same list again, which the steps after it join
        let own = definition.made;
        if (own === undefined) {
          own = { ...definition };
          own.counter = `new:${++this.newLists}`;
          // a list made afresh has a style of its own, as the core writes it
          if (own.style.includes(":")) {
            own.style = own.counter;
          }
          if (definition.style.startsWith("default:")) {
            definition.made = own;
          }
        }
        list.setAttribute("data-odr-list", JSON.stringify(own));
        if (own.indent !== undefined) {
          list.style.marginLeft = own.indent;
        }
        this.place(list, paragraph.parentNode!, paragraph);
        restart = definition.levels[0].start;
      }
      top = list;
      for (let depth = 0; depth < level; ++depth) {
        const last = list.lastElementChild!;
        let sub = last.lastElementChild as HTMLElement | null;
        if (!isList(sub)) {
          sub = newBox("odr-list", "list");
          this.place(sub, last, null);
        }
        list = sub;
      }
      this.place(item, list, null);
    }
    const counter = counterOf(top, definitionOf(top)!);
    this.fill(item, paragraph, definition, level, counter, restart);

    // a list after it that counts on joins, as the core joins one that
    // continues the numbering or, in a docx, has the same `w:numId`
    const following = top.nextElementSibling;
    if (
      styleNameOf(following) === definition.style &&
      counterOf(following!, definitionOf(following)!) === counter
    ) {
      this.joinLists(top, following!);
    }
  }

  /// Moves the items of @p next, the list right after @p list, into it and
  /// takes it away; an item with no paragraph of its own goes into the item
  /// before it.
  private joinLists(list: Element, next: Element) {
    for (let item = next.firstElementChild; item !== null;) {
      const following: Element | null = item.nextElementSibling;
      const last = list.lastElementChild;
      if (isItem(last) && isList(item.firstElementChild)) {
        this.joinItem(last, item);
      } else {
        this.place(item, list, null);
      }
      item = following;
    }
    this.drop(next);
  }

  /// Moves what @p item, with no paragraph of its own, holds into the item
  /// @p last before it and takes it away.
  private joinItem(last: Element, item: Element) {
    const first = item.firstElementChild;
    for (let child = first; child !== null;) {
      const sibling: Element | null = child.nextElementSibling;
      const tail = last.lastElementChild;
      if (child === first && isList(tail)) {
        this.joinLists(tail, child);
      } else {
        this.place(child, last, null);
      }
      child = sibling;
    }
    this.drop(item);
  }

  /// Puts @p paragraph into @p list, `{type, level, style, indent}` as the wire
  /// has it, or out of its list where that is null; null where the core would
  /// refuse. A list made for it is moved in by `indent`.
  setParagraphList(
    paragraph: HTMLElement,
    list: ParagraphList | null,
  ): Step | null {
    let definition: ListDefinition | null = null;
    let wire: ParagraphList | null = null;
    if (list !== null) {
      definition = this.owner.lists.definitionFor(paragraph, list);
      if (
        definition?.levels[list.level] === undefined ||
        (list.level > 0 && deepestFor(paragraph, definition.style) < list.level)
      ) {
        return null;
      }
      wire = { type: list.type, level: list.level };
      if (!definition.style.includes(":")) {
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
      apply: () => {
        this.listLog = [];
        if (
          definition === null ||
          !this.shift(paragraph, definition, list!.level)
        ) {
          this.leave(paragraph);
          if (definition !== null) {
            this.join(paragraph, definition, list!.level);
          }
        }
        log = this.listLog;
        this.listLog = null;
        this.owner.lists.renumber();
      },
      revert: () => {
        for (let i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        this.owner.lists.renumber();
      },
    };
  }

  /// The nearest top-level list before @p top that numbers its first level,
  /// one that counts with it if there is any, null where there is none.
  private numberedBefore(top: Element) {
    let found: Element | null = null;
    let shared: Element | null = null;
    const family = definitionOf(top)!.family;
    const own = Array.from(top.children).find(itemCounted);
    const counter = own === undefined ? undefined : countOf(own).counter;
    const lists = this.owner.model
      .modelRoot()
      .querySelectorAll("div.odr-list[data-odr-list]");
    for (let i = 0; i < lists.length && lists[i] !== top; ++i) {
      const first = definitionOf(lists[i])!.levels[0];
      if (first !== undefined && isOrdered(first.format)) {
        found = lists[i];
        if (
          family !== undefined
            ? definitionOf(found)!.family === family
            : Array.from(found.children).some(
                (item) =>
                  itemCounted(item) && countOf(item).counter === counter,
              )
        ) {
          shared = found;
        }
      }
    }
    return shared ?? found;
  }

  /// Makes the items from @p item on that count with it, and their lists,
  /// count on after the list @p numbered, in its style.
  private continueAfter(item: Element, numbered: Element) {
    const definition = definitionOf(numbered)!;
    const last = Array.from(numbered.children).filter(itemCounted).pop()!;
    const counter = countOf(last).counter;
    const from = countOf(item).counter;
    const items = this.owner.model
      .modelRoot()
      .querySelectorAll("div.odr-list-item[data-odr-count]");
    let after = false;
    for (const each of items) {
      after ||= each === item;
      const count = countOf(each);
      if (!after || count.counter !== from) {
        continue;
      }
      const adopted = {
        ...definition.levels[count.level],
      } as ListCount;
      adopted.counter = counter;
      adopted.level = count.level;
      if (count.level > 0) {
        adopted.above = definition.levels.slice(0, count.level);
      }
      if (each !== item && count.restart) {
        adopted.restart = true;
        adopted.start = count.start;
      }
      this.setCount(each, adopted);
      const top = topListOf(each.firstElementChild ?? each);
      if (top !== null && styleNameOf(top) !== definition.style) {
        this.setDefinition(top, definition);
      }
    }
  }

  /// Marks the level of the item @p paragraph opens with @p label in every
  /// list of its style, or of its family where the core states one; null
  /// where the core would refuse.
  setListLabel(paragraph: HTMLElement, label: LevelLabel): Step | null {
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
    const reaches = (list: Element) => {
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
      apply: () => {
        this.listLog = [];
        // a pptx level may hold both kinds; the label is for its own
        const kind = (at: ListLevel) =>
          isOrdered(at.format) === (label.bullet === undefined);
        const lists = this.owner.model
          .modelRoot()
          .querySelectorAll("div.odr-list[data-odr-list]");
        Array.from(lists)
          .filter(reaches)
          .forEach((list) => {
            const own = { ...definitionOf(list)! };
            if (kind(own.levels[level])) {
              own.levels = own.levels.slice();
              own.levels[level] = relabelled(own.levels[level], label);
              this.setDefinition(list, own);
            }
            const items = list.querySelectorAll(
              "div.odr-list-item[data-odr-count]",
            );
            items.forEach((each) => {
              const counted = countOf(each);
              if (counted.level === level) {
                if (kind(counted)) {
                  this.setCount(each, relabelled(counted, label));
                }
              } else if (
                counted.level > level &&
                counted.above !== undefined &&
                kind(counted.above[level])
              ) {
                const above = counted.above.slice();
                above[level] = relabelled(above[level], label);
                this.updateCount(each, { above });
              }
            });
          });
        log = this.listLog;
        this.listLog = null;
        this.owner.lists.renumber();
      },
      revert: () => {
        for (let i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        this.owner.lists.renumber();
      },
    };
  }

  /// Starts the numbering at the item @p paragraph opens again at @p start,
  /// or lets it count on where that is null; null where the core would
  /// refuse.
  setListStart(paragraph: HTMLElement, start: number | null): Step | null {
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
      this.numberedBefore(top) !== null
    ) {
      continuations.add(op);
    }
    return {
      ops: [op],
      apply: () => {
        this.listLog = [];
        // a redo of the change before may have made it anew
        const item = itemOf(paragraph)!;
        const top = topListOf(paragraph)!;
        const levels = definitionOf(top)!.levels;
        if (start !== null) {
          this.updateCount(item, { restart: true, start });
        } else if (top.firstElementChild !== item) {
          this.updateCount(item, { restart: false, start: levels[0].start });
        } else {
          const numbered = this.numberedBefore(top);
          if (numbered !== null) {
            this.continueAfter(item, numbered);
            if (top.previousElementSibling === numbered) {
              this.joinLists(numbered, top);
            }
          }
        }
        log = this.listLog;
        this.listLog = null;
        this.owner.lists.renumber();
      },
      revert: () => {
        for (let i = log.length - 1; i >= 0; --i) {
          log[i]();
        }
        this.owner.lists.renumber();
      },
    };
  }
}
