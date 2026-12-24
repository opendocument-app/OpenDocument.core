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
import type { TextEditor } from "./text-editor.ts";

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
  return Object.assign(
    {},
    level,
    label.bullet !== undefined ? { label: label.bullet } : label,
  );
}

export class ListChanges extends Part<TextEditor> {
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
    const count = Object.assign({}, countOf(item), fields);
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

  /// Moves what follows @p after in @p box into a copy of it after it, and
  /// answers the copy.
  private cutAfter(box: Element, after: Node) {
    const copy = shellCopy(box, null);
    this.place(copy, box.parentNode!, box.nextSibling);
    for (let node = after.nextSibling; node !== null;) {
      const next: ChildNode | null = node.nextSibling;
      this.place(node, copy, null);
      node = next;
    }
    return copy;
  }

  /// Takes @p paragraph out of every list around it, as the core does: the
  /// items and lists it leaves are cut around it.
  private leave(paragraph: HTMLElement) {
    while (isItem(paragraph.parentElement)) {
      const item = paragraph.parentElement!;
      const list = item.parentElement!;
      const itemEmptied = item.firstElementChild === paragraph;
      const listEmptied = itemEmptied && list.firstElementChild === item;
      if (paragraph.nextElementSibling !== null) {
        const rest = this.cutAfter(item, paragraph);
        if (rest.hasAttribute("data-odr-count")) {
          const count = Object.assign({}, countOf(item));
          delete count.restart;
          this.setCount(rest, count);
        }
      }
      if (item.nextElementSibling !== null) {
        const after = this.cutAfter(list, item);
        // a restart stays with the numbering
        const next = after.firstElementChild;
        if (itemEmptied && restarts(item) && itemCounted(next)) {
          this.updateCount(next, { restart: true, start: countOf(item).start });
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
    const marker = paragraph.querySelector(":scope > x-s.odr-list-marker");
    if (marker !== null) {
      this.drop(marker);
    }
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
          own = Object.assign({}, definition);
          own.counter = `new:${++this.newLists}`;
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
    this.setCount(item, count);
    this.place(paragraph, item, null);
    const marker = document.createElement("x-s");
    marker.className = "odr-list-marker";
    this.place(marker, paragraph, paragraph.firstChild);

    // a list after it that counts on joins, as the core joins one that
    // continues the numbering or, in a docx, has the same `w:numId`
    const following = top.nextElementSibling;
    if (
      styleNameOf(following) === definition.style &&
      counterOf(following!, definitionOf(following)!) === count.counter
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
      const first = item.firstElementChild;
      if (isItem(last) && isList(first)) {
        for (let child: Element | null = first; child !== null;) {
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
      } else {
        this.place(item, list, null);
      }
      item = following;
    }
    this.drop(next);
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
      apply: () => {
        this.listLog = [];
        this.leave(paragraph);
        if (definition !== null) {
          this.join(paragraph, definition, list!.level);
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
    return shared || found;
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
      this.setCount(items[i], adopted);
      const top = topListOf(items[i].firstElementChild || items[i]);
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
      apply: () => {
        this.listLog = [];
        // a pptx level may hold both kinds; the label is for its own
        const kind = function (at: ListLevel) {
          return isOrdered(at.format) === (label.bullet === undefined);
        };
        const lists = this.owner.model
          .modelRoot()
          .querySelectorAll("div.odr-list[data-odr-list]");
        Array.from(lists)
          .filter(reaches)
          .forEach((list) => {
            const own = Object.assign({}, definitionOf(list)!);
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
