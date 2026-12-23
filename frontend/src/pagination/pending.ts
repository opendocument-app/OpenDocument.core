// The blocks after the last page, which show unformatted.

import { fragment } from "./source.ts";
import { type Item, flow, pending } from "./state.ts";

// The unformatted blocks sit in chunks that skip layout while offscreen, so
// measuring a page does not lay out every block still after it. Chrome also
// walks every `content-visibility` element on each style update, which is
// why the chunks carry it rather than each block.
const chunkSize = 64;

function estimate(chunk: HTMLElement) {
  // 3em a block until the chunk is shown, then the size it was shown at
  chunk.style.containIntrinsicBlockSize = `auto ${3 * chunk.childElementCount}em`;
}

function appendPending(node: Node) {
  let chunk = pending.lastElementChild as HTMLElement | null;
  if (!chunk || chunk.childElementCount >= chunkSize) {
    chunk = document.createElement("div");
    chunk.className = "odr-pagination-chunk";
    pending.appendChild(chunk);
  }
  chunk.appendChild(node);
  estimate(chunk);
}

function leavePending(node: HTMLElement) {
  const chunk = node.parentNode as HTMLElement | null;
  node.remove();
  if (chunk && chunk.parentNode === pending) {
    if (chunk.firstChild) estimate(chunk);
    else chunk.remove();
  }
}

/// The pending block after @p node, across chunks.
function nextPending(node: Node): ChildNode | null {
  if (node.nextSibling) return node.nextSibling;
  for (let c = node.parentNode!.nextSibling; c; c = c.nextSibling) {
    if (c.firstChild) return c.firstChild;
  }
  return null;
}

export function dropTail(item: Item) {
  if (item.tail) leavePending(item.tail);
  item.tail = null;
}

/// With @p detached, the caller places the new tail.
export function tail(item: Item, offset: number, detached?: boolean) {
  dropTail(item);
  if (offset < item.map.length || (offset === 0 && item.map.length === 0)) {
    item.tail = fragment(item, offset, item.map.length);
    if (!detached) appendPending(item.tail);
  }
}

/// Puts the tails of the blocks from `flow.index` on in their order.
export function placeTails() {
  // New tails go in as one batch per run, before the tail that follows them.
  let following: HTMLElement | null = null,
    batch: DocumentFragment | null = null;
  function place() {
    if (batch === null) return;
    const first = batch.firstChild as HTMLElement | null;
    if (following) {
      following.parentNode!.insertBefore(batch, following);
      estimate(following.parentNode as HTMLElement);
    } else {
      while (batch.firstChild) appendPending(batch.firstChild);
    }
    following = first;
    batch = null;
  }
  for (let k = flow.queue.length - 1; k >= flow.index; --k) {
    const remaining = flow.queue[k].tail;
    if (!remaining) continue;
    if (!remaining.parentNode) {
      batch = batch || document.createDocumentFragment();
      batch.insertBefore(remaining, batch.firstChild);
      continue;
    }
    place();
    if (nextPending(remaining) !== following) {
      const chunk = remaining.parentNode as HTMLElement;
      if (following) following.parentNode!.insertBefore(remaining, following);
      else appendPending(remaining);
      if (following) estimate(following.parentNode as HTMLElement);
      if (!chunk.firstChild) chunk.remove();
      else estimate(chunk);
    }
    following = remaining;
  }
  place();
}
