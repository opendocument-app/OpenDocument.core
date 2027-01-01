// An edit, laid out from the page it reaches on.

import { elementOf } from "../dom.ts";
import type { SourceSelection } from "../odr.ts";
import { type Checkpoint, type Item } from "./pagination.ts";
import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

/// What `update` reads of a `MutationRecord`.
export interface ChangeRecord {
  type: MutationRecordType;
  target: Node;
  addedNodes?: NodeList;
  removedNodes?: NodeList;
}

/// What an edit changes of the queue.
interface Edit {
  changed: Set<Item>;
  /// The index of the first block that is changed, new, moved or gone.
  earliest: number;
  /// Whether it changes the text of runs alone.
  textOnly: boolean;
}

export class Edits extends Part<Pagination> {
  private get flow() {
    return this.owner.flow;
  }

  /// What @p records change of the queue, which becomes @p next.
  private editOf(records: ChangeRecord[], next: Item[]): Edit {
    const queue = this.flow.queue;
    const edit = {
      changed: new Set<Item>(),
      earliest: queue.length,
      textOnly: true,
    };
    const touch = (node: Node) => {
      for (
        let n: Node | null = node.nodeType === 1 ? node : node.parentNode;
        n && n !== this.owner.original;
        n = n.parentNode
      ) {
        const item = this.owner.source.sources.get(n);
        if (item) {
          edit.changed.add(item);
          const at = queue.indexOf(item);
          if (at >= 0) {
            edit.earliest = Math.min(edit.earliest, at);
          }
          return;
        }
      }
    };
    records.forEach((r) => {
      if (
        r.type !== "characterData" &&
        !(
          r.type === "childList" &&
          r.target.nodeName === "X-S" &&
          Array.from(r.addedNodes!)
            .concat(Array.from(r.removedNodes!))
            .every((n) => n.nodeType === 3)
        )
      ) {
        edit.textOnly = false;
      }
      const target = elementOf(r.target);
      if (
        target &&
        (target.closest("style") ||
          (r.type === "attributes" &&
            (target === this.owner.original ||
              target.matches(".odr-text-flow"))))
      ) {
        edit.earliest = 0;
      }
      touch(r.target);
      Array.from(r.removedNodes ?? []).forEach(touch);
      Array.from(r.addedNodes ?? []).forEach(touch);
    });
    for (let i = 0; i < Math.max(queue.length, next.length); ++i) {
      if (queue[i] !== next[i]) {
        edit.earliest = Math.min(edit.earliest, i);
        break;
      }
    }
    return edit;
  }

  /// The view of @p item that @p edit changes first.
  private firstView(item: Item, edit: Edit): HTMLElement {
    if (!edit.textOnly || item.node.querySelector("br")) {
      return item.views[0];
    }
    const before = item.text;
    const after = item.node.textContent;
    let prefix = 0;
    while (
      prefix < before.length &&
      prefix < after.length &&
      before[prefix] === after[prefix]
    ) {
      ++prefix;
    }
    return (
      item.views.find((n) => this.owner.view.mapping(n)!.end >= prefix) ??
      item.views[0]
    );
  }

  /// The index of the page to lay out from: the one before @p edit, as a
  /// smaller block may fit into what that leaves free. It starts at a block
  /// that is still in @p next.
  private pageBefore(edit: Edit, next: Item[]): number {
    const pages = this.flow.pages;
    const affected = this.flow.queue[edit.earliest];
    let index = pages.length - 1;
    if (affected?.views.length) {
      const first = this.firstView(affected, edit).closest(
        ".odr-pagination-page",
      );
      index = pages.findIndex((p) => p.node === first);
    }
    index = Math.max(0, index - 1);
    while (index > 0 && !next.includes(pages[index].checkpoint.item)) {
      --index;
    }
    return index;
  }

  /// Takes the pages from @p from on away, and @p next as the queue. Answers
  /// where the first of them started.
  private cutPages(from: number, next: Item[]): Checkpoint {
    // The first page starts at the first block, which may be a new one.
    const checkpoint =
      from > 0
        ? this.flow.pages[from].checkpoint
        : { item: next[0], offset: 0, pendingBreak: false };
    this.flow.restartKey = from > 0 ? this.flow.pages[from].layout : "root";
    this.flow.index = Math.max(0, next.indexOf(checkpoint.item));
    this.flow.replacingPages = this.flow.pages.length - from;
    this.flow.pages.splice(from).forEach((p) => {
      p.node.remove();
    });
    this.flow.oversized = this.flow.pages.filter((p) => p.oversized).length;
    const kept = new Set(next);
    this.flow.queue.forEach((item) => {
      item.views = item.views.filter((n) => n.isConnected);
      if (!kept.has(item)) {
        this.owner.tails.dropTail(item);
      }
    });
    this.flow.queue = next;
    this.flow.current = null;
    this.flow.pendingBreak = checkpoint.pendingBreak;
    return checkpoint;
  }

  /// Makes the tails of the blocks from @p checkpoint on what @p edit left.
  private refreshTails(checkpoint: Checkpoint, edit: Edit) {
    for (let i = this.flow.index; i < this.flow.queue.length; ++i) {
      const item = this.flow.queue[i];
      const offset = i === this.flow.index ? checkpoint.offset : 0;
      const changed = edit.changed.has(item);
      item.needsPage = false;
      item.after = undefined;
      if (changed || !item.map) {
        item.map = this.owner.view.textMap(item.node);
        item.text = item.node.textContent;
      }
      if (!item.tail || item.offset !== offset || changed) {
        this.owner.tails.tail(item, offset, true);
      }
      item.offset = offset;
    }
    this.owner.tails.placeTails();
  }

  /// With @p change, a change of style to make once the reading position is
  /// taken.
  readonly update = (
    records: ChangeRecord[],
    selection: SourceSelection | null,
    change?: () => void,
  ) => {
    if (this.owner.passes.restartPending) {
      if (change) {
        change();
      }
      this.owner.passes.layOut();
      return;
    }
    if (!this.flow.active || !records.length) {
      this.owner.passes.schedule();
      return;
    }
    // Removing page boxes can immediately clamp the browser's scroll offset.
    const restorePosition = this.owner.place.readingPosition(true);
    if (change) {
      change();
    }
    // Keep the scroll range until budgeted reflow has rebuilt the visible pages.
    this.owner.column.style.minHeight = `${this.owner.column.offsetHeight}px`;
    this.owner.passes.pause();
    const next = this.owner.source.collect();
    const edit = this.editOf(records, next);
    const from = this.cutPages(this.pageBefore(edit, next), next);
    this.refreshTails(from, edit);
    // Render the affected visible area now; distant pages remain frame-budgeted.
    // The line being typed on cannot wait: a browser scrolls to the caret.
    const typedOn = selection && this.owner.place.blockOf(selection.focus);
    const reading = change && restorePosition.point;
    this.owner.passes.step(
      restorePosition,
      typedOn && edit.changed.has(typedOn)
        ? typedOn
        : reading
          ? this.owner.place.blockOf(reading)
          : null,
    );
    this.owner.view.restore(selection);
    this.owner.passes.schedule();
    this.owner.passes.busy();
  };
}
