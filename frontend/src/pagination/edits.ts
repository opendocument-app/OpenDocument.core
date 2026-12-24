// An edit, laid out from the page it reaches on.

import type { SourceSelection } from "../odr.ts";
import { type Item } from "./pagination.ts";
import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

/// What `update` reads of a `MutationRecord`.
export interface ChangeRecord {
  type: MutationRecordType;
  target: Node;
  addedNodes?: NodeList;
  removedNodes?: NodeList;
}

export class Edits extends Part<Pagination> {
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
    if (!this.owner.flow.active || !records.length) {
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
    const changed = new Set<Item>();
    const old = this.owner.flow.queue;
    const next = this.owner.source.collect();
    const nextSet = new Set(next);
    let earliest = old.length;
    let textOnly = true;
    const touch = (node: Node) => {
      for (
        let n: Node | null = node.nodeType === 1 ? node : node.parentNode;
        n && n !== this.owner.original;
        n = n.parentNode
      ) {
        const item = this.owner.source.sources.get(n);
        if (item) {
          changed.add(item);
          const at = old.indexOf(item);
          if (at >= 0) {
            earliest = Math.min(earliest, at);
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
        textOnly = false;
      }
      const target =
        r.target.nodeType === 1
          ? (r.target as Element)
          : r.target.parentElement;
      if (
        target &&
        (target.closest("style") ||
          (r.type === "attributes" &&
            (target === this.owner.original ||
              target.matches(".odr-text-flow"))))
      ) {
        earliest = 0;
      }
      touch(r.target);
      Array.from(r.removedNodes ?? []).forEach(touch);
      Array.from(r.addedNodes ?? []).forEach(touch);
    });
    for (let i = 0; i < Math.max(old.length, next.length); ++i) {
      if (old[i] !== next[i]) {
        earliest = Math.min(earliest, i);
        break;
      }
    }
    let pageIndex = this.owner.flow.pages.length - 1;
    if (old[earliest]?.views.length) {
      const affected = old[earliest];
      let firstView = affected.views[0];
      if (textOnly && !affected.node.querySelector("br")) {
        const before = affected.text;
        const after = affected.node.textContent;
        let prefix = 0;
        while (
          prefix < before.length &&
          prefix < after.length &&
          before[prefix] === after[prefix]
        ) {
          ++prefix;
        }
        const fragmentIndex = affected.views.findIndex(
          (n) => this.owner.view.mapping(n)!.end >= prefix,
        );
        if (fragmentIndex >= 0) {
          firstView = affected.views[fragmentIndex];
        }
      }
      const first = firstView.closest(".odr-pagination-page");
      pageIndex = this.owner.flow.pages.findIndex((p) => p.node === first);
    }
    // A smaller block may now fit in the unused space on the preceding page.
    pageIndex = Math.max(0, pageIndex - 1);
    while (
      pageIndex > 0 &&
      !next.includes(this.owner.flow.pages[pageIndex].checkpoint.item)
    ) {
      --pageIndex;
    }
    // The first page starts at the first block, which may be a new one.
    const checkpoint =
      pageIndex > 0
        ? this.owner.flow.pages[pageIndex].checkpoint
        : { item: next[0], offset: 0, pendingBreak: false };
    this.owner.flow.restartKey =
      pageIndex > 0 ? this.owner.flow.pages[pageIndex].layout : "root";
    this.owner.flow.index = Math.max(0, next.indexOf(checkpoint.item));
    this.owner.flow.replacingPages = this.owner.flow.pages.length - pageIndex;
    this.owner.flow.pages.splice(pageIndex).forEach((p) => {
      p.node.remove();
    });
    this.owner.flow.oversized = this.owner.flow.pages.filter(
      (p) => p.oversized,
    ).length;
    old.forEach((item) => {
      item.views = item.views.filter((n) => n.isConnected);
      if (!nextSet.has(item)) {
        this.owner.tails.dropTail(item);
      }
    });
    this.owner.flow.queue = next;
    this.owner.flow.current = null;
    this.owner.flow.pendingBreak = checkpoint.pendingBreak;
    for (let j = this.owner.flow.index; j < this.owner.flow.queue.length; ++j) {
      const item = this.owner.flow.queue[j];
      const offset = j === this.owner.flow.index ? checkpoint.offset : 0;
      item.needsPage = false;
      item.after = undefined;
      if (changed.has(item) || !item.map) {
        item.map = this.owner.view.textMap(item.node);
        item.text = item.node.textContent;
      }
      if (!item.tail || item.offset !== offset || changed.has(item)) {
        this.owner.tails.tail(item, offset, true);
      }
      item.offset = offset;
    }
    this.owner.tails.placeTails();
    // Render the affected visible area now; distant pages remain frame-budgeted.
    // The line being typed on cannot wait: a browser scrolls to the caret.
    const typedOn = selection && this.owner.place.blockOf(selection.focus);
    const reading = change && restorePosition.point;
    this.owner.passes.step(
      restorePosition,
      typedOn && changed.has(typedOn)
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
