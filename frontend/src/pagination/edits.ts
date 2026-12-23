// An edit, laid out from the page it reaches on.

import type { SourceSelection } from "../odr.ts";
import {
  busy,
  layOut,
  pause,
  restartPending,
  schedule,
  step,
} from "./passes.ts";
import { dropTail, placeTails, tail } from "./pending.ts";
import { blockOf, readingPosition } from "./place.ts";
import { collect, sources } from "./source.ts";
import { type Item, column, flow, original, view } from "./state.ts";

/// What `update` reads of a `MutationRecord`.
export interface ChangeRecord {
  type: MutationRecordType;
  target: Node;
  addedNodes?: NodeList;
  removedNodes?: NodeList;
}

/// With @p change, a change of style to make once the reading position is
/// taken.
export function update(
  records: ChangeRecord[],
  selection: SourceSelection | null,
  change?: () => void,
) {
  if (restartPending) {
    if (change) change();
    layOut();
    return;
  }
  if (!flow.active || !records.length) {
    schedule();
    return;
  }
  // Removing page boxes can immediately clamp the browser's scroll offset.
  const restorePosition = readingPosition(true);
  if (change) change();
  // Keep the scroll range until budgeted reflow has rebuilt the visible pages.
  column.style.minHeight = `${column.offsetHeight}px`;
  pause();
  let changed = new Set<Item>(),
    old = flow.queue,
    next = collect(),
    nextSet = new Set(next),
    earliest = old.length;
  let textOnly = true;
  function touch(node: Node) {
    for (
      let n: Node | null = node.nodeType === 1 ? node : node.parentNode;
      n && n !== original;
      n = n.parentNode
    ) {
      const item = sources.get(n);
      if (item) {
        changed.add(item);
        const at = old.indexOf(item);
        if (at >= 0) earliest = Math.min(earliest, at);
        return;
      }
    }
  }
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
    )
      textOnly = false;
    const target =
      r.target.nodeType === 1 ? (r.target as Element) : r.target.parentElement;
    if (
      target &&
      (target.closest("style") ||
        (r.type === "attributes" &&
          (target === original || target.matches(".odr-text-flow"))))
    )
      earliest = 0;
    touch(r.target);
    Array.from(r.removedNodes || []).forEach(touch);
    Array.from(r.addedNodes || []).forEach(touch);
  });
  for (let i = 0; i < Math.max(old.length, next.length); ++i) {
    if (old[i] !== next[i]) {
      earliest = Math.min(earliest, i);
      break;
    }
  }
  let pageIndex = flow.pages.length - 1;
  if (old[earliest] && old[earliest].views.length) {
    let affected = old[earliest],
      firstView = affected.views[0];
    if (textOnly && !affected.node.querySelector("br")) {
      let before = affected.text,
        after = affected.node.textContent,
        prefix = 0;
      while (
        prefix < before.length &&
        prefix < after.length &&
        before[prefix] === after[prefix]
      )
        ++prefix;
      const fragmentIndex = affected.views.findIndex(
        (n) => view.mapping(n)!.end >= prefix,
      );
      if (fragmentIndex >= 0) firstView = affected.views[fragmentIndex];
    }
    const first = firstView.closest(".odr-pagination-page");
    pageIndex = flow.pages.findIndex((p) => p.node === first);
  }
  // A smaller block may now fit in the unused space on the preceding page.
  pageIndex = Math.max(0, pageIndex - 1);
  while (
    pageIndex > 0 &&
    next.indexOf(flow.pages[pageIndex].checkpoint.item) < 0
  )
    --pageIndex;
  // The first page starts at the first block, which may be a new one.
  const checkpoint =
    pageIndex > 0
      ? flow.pages[pageIndex].checkpoint
      : { item: next[0], offset: 0, pendingBreak: false };
  flow.restartKey = pageIndex > 0 ? flow.pages[pageIndex].layout : "root";
  flow.index = Math.max(0, next.indexOf(checkpoint.item));
  flow.replacingPages = flow.pages.length - pageIndex;
  flow.pages.splice(pageIndex).forEach((p) => {
    p.node.remove();
  });
  flow.oversized = flow.pages.filter((p) => p.oversized).length;
  old.forEach((item) => {
    item.views = item.views.filter((n) => n.isConnected);
    if (!nextSet.has(item)) dropTail(item);
  });
  flow.queue = next;
  flow.current = null;
  flow.pendingBreak = checkpoint.pendingBreak;
  for (let j = flow.index; j < flow.queue.length; ++j) {
    const item = flow.queue[j],
      offset = j === flow.index ? checkpoint.offset : 0;
    item.needsPage = false;
    item.after = undefined;
    if (changed.has(item) || !item.map) {
      item.map = view.textMap(item.node);
      item.text = item.node.textContent;
    }
    if (!item.tail || item.offset !== offset || changed.has(item))
      tail(item, offset, true);
    item.offset = offset;
  }
  placeTails();
  // Render the affected visible area now; distant pages remain frame-budgeted.
  // The line being typed on cannot wait: a browser scrolls to the caret.
  const typedOn = selection && blockOf(selection.focus);
  const reading = change && restorePosition.point;
  step(
    restorePosition,
    typedOn && changed.has(typedOn)
      ? typedOn
      : reading
        ? blockOf(reading)
        : null,
  );
  view.restore(selection);
  schedule();
  busy();
}
