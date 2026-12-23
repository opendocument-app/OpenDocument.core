// Maps temporary page fragments to the document editor's authoritative DOM.

import {
  type Affinity,
  type Boundary,
  type Mapping,
  type Projection,
  type SourcePoint,
  type SourceSelection,
  type TextMap,
  type TextMapEntry,
  odr,
} from "./odr.ts";

/// A composition under way in the fragment `view`: the text of `source` is
/// `prefix`, what `view` holds, and `suffix`.
interface Composition {
  view: Element;
  paragraph: Element | null;
  filler: HTMLBRElement | null;
  source: Element;
  prefix: string;
  suffix: string;
}

let source: HTMLElement;
let projection: Projection | null = null,
  depth = 0,
  desired: SourceSelection | null = null,
  composing: Composition | null = null,
  queued: MutationRecord[] = [];
const mappings = new WeakMap<Node, Mapping>(),
  elements = new Map<string, Element>();
let observer: MutationObserver;

function active(): boolean {
  return projection !== null && projection.active();
}
function textMap(node: Node): TextMap {
  let entries: TextMapEntry[] = [],
    length = 0;
  const walker = document.createTreeWalker(
    node,
    NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT,
  );
  for (let n = walker.nextNode(); n; n = walker.nextNode()) {
    const size =
      n.nodeType === 3 ? (n as Text).length : n.nodeName === "BR" ? 1 : 0;
    if (size) {
      entries.push({ node: n, start: length, end: length + size });
      length += size;
    }
  }
  return { root: node, entries, length };
}
function boundary(map: TextMap, offset: number): Boundary {
  if (offset <= 0) return [map.root, 0];
  if (offset >= map.length) return [map.root, map.root.childNodes.length];
  let low = 0,
    high = map.entries.length - 1;
  while (low < high) {
    const middle = (low + high) >> 1;
    if (map.entries[middle].end <= offset) low = middle + 1;
    else high = middle;
  }
  const entry = map.entries[low],
    n = entry.node;
  return n.nodeType === 3
    ? [n, offset - entry.start]
    : [
        n.parentNode!,
        Array.prototype.indexOf.call(n.parentNode!.childNodes, n),
      ];
}
function range(map: TextMap, start: number, end: number): Range {
  const r = document.createRange(),
    a = boundary(map, start),
    b = boundary(map, end);
  r.setStart(a[0], a[1]);
  r.setEnd(b[0], b[1]);
  return r;
}
function offsetIn(root: Node, node: Node, offset: number): number {
  const r = document.createRange();
  r.selectNodeContents(root);
  r.setEnd(node, offset);
  return textMap(r.cloneContents()).length;
}
function address(id: string): Element | null {
  let element: Element | null | undefined = elements.get(id);
  if (!element || !source.contains(element)) {
    element = source.querySelector(`[data-odr-id="${id}"]`);
    if (element) elements.set(id, element);
  }
  return element;
}
/// Where the first mapped fragment in @p child starts, or the last one ends.
function edge(child: Node, end: boolean): SourcePoint | null {
  if (child.nodeType !== 1) return null;
  let mapped: Element | null | undefined = mappings.has(child)
    ? (child as Element)
    : null;
  if (!mapped) {
    const candidates = Array.from(
      (child as Element).querySelectorAll(
        "[data-odr-fragment], [data-odr-source-id]",
      ),
    );
    if (end) candidates.reverse();
    mapped = candidates.find((n) => mappings.has(n));
  }
  return mapped
    ? sourcePoint(
        mapped,
        end ? mapped.childNodes.length : 0,
        end ? "upstream" : "downstream",
      )
    : null;
}
function sourcePoint(
  node: Node | null,
  offset: number,
  affinity?: Affinity | null,
): SourcePoint | null {
  if (!node) return null;
  const element = node.nodeType === 1 ? (node as Element) : node.parentElement;
  if (source.contains(node)) {
    const addressed =
      element && element.closest("x-s[data-odr-id], x-p[data-odr-id]");
    const owner = addressed || (element && element.closest("x-p"));
    return owner
      ? {
          element: owner,
          offset: offsetIn(owner, node, offset),
          affinity: affinity || "downstream",
        }
      : { node, offset };
  }
  let view = element;
  while (view && !mappings.has(view)) view = view.parentElement;
  if (!view) {
    if (!active()) return { node, offset };
    if (node.nodeType !== 1) return null;
    // Native selections can end between page-body children, outside a run.
    for (let i = offset; i < node.childNodes.length; ++i) {
      const following = edge(node.childNodes[i], false);
      if (following) return following;
    }
    for (let j = offset - 1; j >= 0; --j) {
      const preceding = edge(node.childNodes[j], true);
      if (preceding) return preceding;
    }
    return null;
  }
  const record = mappings.get(view)!;
  const local = offsetIn(view, node, offset);
  const point = boundary(textMap(record.source), record.start + local);
  return sourcePoint(
    point[0],
    point[1],
    affinity || (local === textMap(view).length ? "upstream" : "downstream"),
  );
}
function sourceBoundary(point: SourcePoint | null): Boundary | null {
  if (!point) return null;
  return point.element
    ? boundary(textMap(point.element), point.offset)
    : point.node && point.node.isConnected
      ? [point.node, point.offset]
      : null;
}
/// The element of a page @p r holds and nothing else, such as a picture,
/// which has no text and so no range of offsets; null for any other range.
function wholeIn(r: Range | StaticRange): Element | null {
  const node = r.startContainer;
  const child = (
    r.endContainer === node && r.endOffset === r.startOffset + 1
      ? node.childNodes[r.startOffset]
      : null
  ) as Element | null;
  return child &&
    child.nodeType === 1 &&
    child.hasAttribute("data-odr-source-id") &&
    !/^(X-S|X-P|BR)$/.test(child.nodeName) &&
    !(child.nodeName === "A" && child.querySelector("x-s") !== null) &&
    mappings.has(child)
    ? child
    : null;
}
function selectedWhole(): Element | null {
  const s = window.getSelection();
  return active() && s && s.rangeCount ? wholeIn(s.getRangeAt(0)) : null;
}
/// What shows the source's @p element in a page, null for nothing yet.
function shown(element: Element | null | undefined): Element | null {
  if (!element || !source.contains(element)) return null;
  if (!active()) return element;
  const id = element.getAttribute("data-odr-id");
  return (
    Array.from(document.querySelectorAll(`[data-odr-source-id="${id}"]`)).find(
      (n) =>
        mappings.has(n) &&
        mappings.get(n)!.source === element &&
        !n.closest(".odr-pagination-pending"),
    ) || null
  );
}
function readSelection(): SourceSelection | null {
  if (desired) return desired;
  const s = window.getSelection();
  if (!s || !s.anchorNode) return null;
  const whole = selectedWhole();
  if (whole) return wholeSelection(mappings.get(whole)!.source);
  const a = sourcePoint(s.anchorNode, s.anchorOffset),
    b = sourcePoint(s.focusNode, s.focusOffset);
  return a && b ? { anchor: a, focus: b } : null;
}
/// The selection of the source's @p element whole, at the caret before it.
function wholeSelection(element: Element): SourceSelection {
  const parent = element.parentNode!;
  const at = sourcePoint(
    parent,
    Array.prototype.indexOf.call(parent.childNodes, element),
  )!;
  return { anchor: at, focus: at, whole: element };
}
function viewBoundary(point: SourcePoint): Boundary | null {
  if (!active()) return sourceBoundary(point);
  if (!point.element) return null;
  return projection!.point(point);
}
function restore(selection: SourceSelection | null) {
  if (!selection) return;
  desired = selection;
  if (depth || composing) return;
  const whole = shown(selection.whole);
  if (whole) {
    const around = document.createRange();
    around.selectNode(whole);
    window.getSelection()!.removeAllRanges();
    window.getSelection()!.addRange(around);
    desired = null;
    return;
  }
  const a = viewBoundary(selection.anchor),
    b = viewBoundary(selection.focus);
  if (a && b) {
    window.getSelection()!.setBaseAndExtent(a[0], a[1], b[0], b[1]);
    desired = null;
  }
}
function flush(records: MutationRecord[]) {
  queued = queued.concat(records);
  if (!active() || composing) return;
  records = queued;
  queued = [];
  const selection = readSelection();
  projection!.update(records, selection);
  restore(selection);
}
function bind<T extends Element>(
  view: T,
  original: Element,
  start: number,
  end: number,
): T {
  mappings.set(view, { source: original, start, end });
  const nodes = [view as Element].concat(
    Array.from(view.querySelectorAll("[data-odr-id], [data-odr-source-id]")),
  );
  nodes.forEach((n) => {
    const id =
      n.getAttribute("data-odr-id") || n.getAttribute("data-odr-source-id");
    if (!id) return;
    const model = address(id);
    if (model) {
      const from = model === original ? 0 : offsetIn(original, model, 0);
      mappings.set(n, {
        source: model,
        start: Math.max(0, start - from),
        end: Math.min(textMap(model).length, end - from),
      });
      n.setAttribute("data-odr-source-id", id);
    }
    n.removeAttribute("data-odr-id");
  });
  [view as Element]
    .concat(Array.from(view.querySelectorAll("[data-odr-source-bookmark]")))
    .forEach((n) => {
      if (n.hasAttribute("data-odr-source-bookmark")) {
        n.id = n.getAttribute("data-odr-source-bookmark")!;
        n.removeAttribute("data-odr-source-bookmark");
      }
    });
  return view;
}
/// The run of @p paragraph with text that is nearest before @p run, else
/// after it.
function besideIn(
  paragraph: Element,
  run: Element,
): { run: Element; before: boolean } | null {
  const runs = Array.from(
    paragraph.querySelectorAll("x-s[data-odr-source-id]"),
  ).filter((n) => n === run || (mappings.has(n) && n.textContent !== ""));
  const at = runs.indexOf(run);
  const before = at > 0;
  const found = runs[before ? at - 1 : at + 1];
  return found ? { run: found, before } : null;
}
/// Selects @p start to @p end of the source's @p run where one fragment shows
/// all of it, for the browser to write over.
function selectInFragment(run: Element, start: number, end: number): boolean {
  const id = run.getAttribute("data-odr-id");
  const view = Array.from(
    document.querySelectorAll(`x-s[data-odr-source-id="${id}"]`),
  ).find((n) => {
    const record = mappings.get(n);
    return (
      record &&
      record.source === run &&
      record.start <= start &&
      record.end >= end &&
      !n.closest(".odr-pagination-pending")
    );
  });
  if (!view) return false;
  const from = mappings.get(view)!.start;
  const r = range(textMap(view), start - from, end - from);
  const s = window.getSelection()!;
  s.setBaseAndExtent(
    r.startContainer,
    r.startOffset,
    r.endContainer,
    r.endOffset,
  );
  return true;
}
function compositionStart(): boolean {
  if (!active() || composing) return false;
  const s = window.getSelection();
  const node = s && s.anchorNode;
  const element =
    node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
  let run = element && element.closest("x-s[data-odr-source-id]");
  let record = run && mappings.get(run);
  if (!run || !record) return false;
  const paragraph = run.closest("x-p");
  let empty = record.source.textContent === "";
  if (empty && paragraph && paragraph.textContent !== "") {
    // the browser writes into the text beside an empty run
    const beside = besideIn(paragraph, run);
    if (beside === null) return false;
    run = beside.run;
    record = mappings.get(run)!;
    empty = false;
    s!.collapse(run, beside.before ? run.childNodes.length : 0);
  }
  let filler: HTMLBRElement | null = null;
  if (empty) {
    // it would write into the next paragraph, as an empty run holds no caret
    filler = document.createElement("br");
    run.textContent = "";
    run.appendChild(filler);
    s!.collapse(run, 0);
  }
  composing = {
    // a browser may still write beside the run, inside its paragraph
    view: empty && paragraph && paragraph.textContent === "" ? paragraph : run,
    paragraph,
    filler,
    source: record.source,
    prefix: record.source.textContent.slice(0, record.start),
    suffix: record.source.textContent.slice(record.end),
  };
  projection!.pause();
  return true;
}
function compositionSync() {
  if (!composing) return;
  // a browser may take the run away with the last of its text
  const erased =
    !composing.view.isConnected &&
    composing.paragraph &&
    composing.paragraph.isConnected;
  if (!composing.view.isConnected && !erased) return;
  const text = erased ? "" : composing.view.textContent;
  if (composing.filler && text !== "") composing.filler.remove();
  const value = composing.prefix + text + composing.suffix;
  if (composing.source.textContent !== value)
    composing.source.textContent = value;
  mappings.get(composing.view)!.end = composing.prefix.length + text.length;
}

function start() {
  source = document.querySelector<HTMLElement>(".odr-pagination-original")!;
  if (!source) return;
  observer = new MutationObserver((records) => {
    if (!active()) return;
    queued = queued.concat(records);
    if (!depth && !composing) flush([]);
  });
  odr.documentView = {
    source,
    active,
    textMap,
    boundary,
    range,
    offsetIn,
    bind,
    mapping(node) {
      return mappings.get(node);
    },
    sourcePoint,
    sourceBoundary,
    viewPoint: viewBoundary,
    capture: readSelection,
    restore,
    connect(renderer) {
      projection = renderer;
      source.querySelectorAll("[data-odr-id]").forEach((node) => {
        elements.set(node.getAttribute("data-odr-id")!, node);
      });
      observer.observe(source, {
        subtree: true,
        childList: true,
        characterData: true,
        attributes: true,
      });
    },
    begin() {
      ++depth;
    },
    end() {
      if (--depth === 0) {
        flush(observer.takeRecords());
        if (desired) restore(desired);
      }
    },
    discardRecords() {
      observer.takeRecords();
      queued = [];
    },
    select(r) {
      restore({
        anchor: sourcePoint(r.startContainer, r.startOffset)!,
        focus: sourcePoint(r.endContainer, r.endOffset)!,
      });
    },
    /// Selects the source's @p element whole.
    selectWhole(element) {
      restore(wholeSelection(element));
    },
    shown,
    /// See `reach` of `pagination.js`.
    reach(element, offset) {
      return projection!.reach(element, offset);
    },
    inputRange(r) {
      if (!active()) return r;
      let whole = wholeIn(r),
        held = whole ? null : selectedWhole();
      if (held) {
        // a browser may state the text around what is selected
        const stated = document.createRange();
        stated.setStart(r.startContainer, r.startOffset);
        stated.setEnd(r.endContainer, r.endOffset);
        if (!stated.collapsed && stated.intersectsNode(held)) whole = held;
      }
      if (whole) {
        const around = document.createRange();
        around.selectNode(mappings.get(whole)!.source);
        return around;
      }
      const a = sourceBoundary(sourcePoint(r.startContainer, r.startOffset));
      const b = sourceBoundary(sourcePoint(r.endContainer, r.endOffset));
      if (!a || !b) return null;
      const result = document.createRange();
      result.setStart(a[0], a[1]);
      result.setEnd(b[0], b[1]);
      return result;
    },
    selectInFragment,
    compositionStart,
    compositionSync,
    isComposing() {
      return composing !== null;
    },
    /// @p settled where the source holds the final text already.
    compositionEnd(settled) {
      if (!composing) return;
      if (!settled) compositionSync();
      const selection = readSelection();
      composing = null;
      desired = selection;
      flush(observer.takeRecords());
    },
  };
}

start();
