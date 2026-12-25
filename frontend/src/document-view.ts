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
  define,
} from "./odr.ts";
import { Installed } from "./lifecycle.ts";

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

function textMap(node: Node): TextMap {
  const entries: TextMapEntry[] = [];
  let length = 0;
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
  if (offset <= 0) {
    return [map.root, 0];
  }
  if (offset >= map.length) {
    return [map.root, map.root.childNodes.length];
  }
  let low = 0;
  let high = map.entries.length - 1;
  while (low < high) {
    const middle = (low + high) >> 1;
    if (map.entries[middle].end <= offset) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  const entry = map.entries[low];
  const n = entry.node;
  return n.nodeType === 3
    ? [n, offset - entry.start]
    : [
        n.parentNode!,
        Array.prototype.indexOf.call(n.parentNode!.childNodes, n),
      ];
}

function range(map: TextMap, start: number, end: number): Range {
  const r = document.createRange();
  const a = boundary(map, start);
  const b = boundary(map, end);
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

function sourceBoundary(point: SourcePoint | null): Boundary | null {
  if (!point) {
    return null;
  }
  return point.element
    ? boundary(textMap(point.element), point.offset)
    : point.node?.isConnected
      ? [point.node, point.offset]
      : null;
}

class SourceView extends Installed {
  private readonly source = this.context.find<HTMLElement>(
    ".odr-pagination-original",
  )!;
  private projection: Projection | null = null;
  private depth = 0;
  private desired: SourceSelection | null = null;
  private composing: Composition | null = null;
  private queued: MutationRecord[] = [];
  private readonly mappings = new WeakMap<Node, Mapping>();
  private readonly elements = new Map<string, Element>();
  private readonly observer = new MutationObserver((records) => {
    if (!this.active()) {
      return;
    }
    this.queued = this.queued.concat(records);
    if (!this.depth && !this.composing) {
      this.flush([]);
    }
  });

  private readonly active = (): boolean => this.projection?.active() ?? false;

  private address(id: string): Element | null {
    let element: Element | null | undefined = this.elements.get(id);
    if (!element || !this.source.contains(element)) {
      element = this.source.querySelector(`[data-odr-id="${id}"]`);
      if (element) {
        this.elements.set(id, element);
      }
    }
    return element;
  }

  /// Where the first mapped fragment in @p child starts, or the last one ends.
  private edge(child: Node, end: boolean): SourcePoint | null {
    if (child.nodeType !== 1) {
      return null;
    }
    let mapped: Element | null | undefined = this.mappings.has(child)
      ? (child as Element)
      : null;
    if (!mapped) {
      const candidates = Array.from(
        (child as Element).querySelectorAll(
          "[data-odr-fragment], [data-odr-source-id]",
        ),
      );
      if (end) {
        candidates.reverse();
      }
      mapped = candidates.find((n) => this.mappings.has(n));
    }
    return mapped
      ? this.sourcePoint(
          mapped,
          end ? mapped.childNodes.length : 0,
          end ? "upstream" : "downstream",
        )
      : null;
  }

  private readonly sourcePoint = (
    node: Node | null,
    offset: number,
    affinity?: Affinity | null,
  ): SourcePoint | null => {
    if (!node) {
      return null;
    }
    const element =
      node.nodeType === 1 ? (node as Element) : node.parentElement;
    if (this.source.contains(node)) {
      const addressed = element?.closest("x-s[data-odr-id], x-p[data-odr-id]");
      const owner = addressed ?? element?.closest("x-p");
      return owner
        ? {
            element: owner,
            offset: offsetIn(owner, node, offset),
            affinity: affinity || "downstream",
          }
        : { node, offset };
    }
    let view = element;
    while (view && !this.mappings.has(view)) {
      view = view.parentElement;
    }
    if (!view) {
      if (!this.active()) {
        return { node, offset };
      }
      if (node.nodeType !== 1) {
        return null;
      }
      // Native selections can end between page-body children, outside a run.
      for (let i = offset; i < node.childNodes.length; ++i) {
        const following = this.edge(node.childNodes[i], false);
        if (following) {
          return following;
        }
      }
      for (let j = offset - 1; j >= 0; --j) {
        const preceding = this.edge(node.childNodes[j], true);
        if (preceding) {
          return preceding;
        }
      }
      return null;
    }
    const record = this.mappings.get(view)!;
    const local = offsetIn(view, node, offset);
    const point = boundary(textMap(record.source), record.start + local);
    return this.sourcePoint(
      point[0],
      point[1],
      affinity || (local === textMap(view).length ? "upstream" : "downstream"),
    );
  };

  /// The element of a page @p r holds and nothing else, such as a picture,
  /// which has no text and so no range of offsets; null for any other range.
  private wholeIn(r: Range | StaticRange): Element | null {
    const node = r.startContainer;
    const child = (
      r.endContainer === node && r.endOffset === r.startOffset + 1
        ? node.childNodes[r.startOffset]
        : null
    ) as Element | null;
    return child?.nodeType === 1 &&
      child.hasAttribute("data-odr-source-id") &&
      !/^(X-S|X-P|BR)$/.test(child.nodeName) &&
      !(child.nodeName === "A" && child.querySelector("x-s") !== null) &&
      this.mappings.has(child)
      ? child
      : null;
  }

  private selectedWhole(): Element | null {
    const s = this.context.selection();
    return this.active() && s?.rangeCount
      ? this.wholeIn(s.getRangeAt(0))
      : null;
  }

  /// See `odr.ts`. The point is as many nodes past an element that is mapped
  /// in the source as it is in the page.
  private readonly caretBeside = (r: Range): Range | null => {
    const parent = r.startContainer;
    if (
      !this.active() ||
      !r.collapsed ||
      parent.nodeType !== 1 ||
      !(parent as Element).closest("x-p") ||
      (parent as Element).closest("x-s[data-odr-source-id]")
    ) {
      return null;
    }
    let first = r.startOffset;
    while (first > 0 && !this.mappings.has(parent.childNodes[first - 1])) {
      --first;
    }
    const own = this.mappings.get(parent);
    const mapped =
      first > 0 ? this.mappings.get(parent.childNodes[first - 1])! : null;
    if (mapped && mapped.end < textMap(mapped.source).length) {
      // the rest of it is on the next page
      return null;
    }
    const before = mapped?.source;
    const home = before
      ? before.parentNode
      : own?.start === 0
        ? own.source
        : null;
    if (!home) {
      return null;
    }
    const nodes = Array.from(home.childNodes);
    const at =
      (before ? nodes.indexOf(before as ChildNode) + 1 : 0) +
      (r.startOffset - first);
    const result = document.createRange();
    result.setStart(home, Math.min(at, nodes.length));
    return result;
  };

  /// What shows the source's @p element in a page, null for nothing yet.
  private readonly shown = (
    element: Element | null | undefined,
  ): Element | null => {
    if (!element || !this.source.contains(element)) {
      return null;
    }
    if (!this.active()) {
      return element;
    }
    const id = element.getAttribute("data-odr-id");
    return (
      this.context
        .findAll(`[data-odr-source-id="${id}"]`)
        .find(
          (n) =>
            this.mappings.has(n) &&
            this.mappings.get(n)!.source === element &&
            !n.closest(".odr-pagination-pending"),
        ) ?? null
    );
  };

  private readonly readSelection = (): SourceSelection | null => {
    if (this.desired) {
      return this.desired;
    }
    const s = this.context.selection();
    if (!s?.anchorNode) {
      return null;
    }
    const whole = this.selectedWhole();
    if (whole) {
      return this.wholeSelection(this.mappings.get(whole)!.source);
    }
    const a = this.sourcePoint(s.anchorNode, s.anchorOffset);
    const b = this.sourcePoint(s.focusNode, s.focusOffset);
    return a && b ? { anchor: a, focus: b } : null;
  };

  /// The selection of the source's @p element whole, at the caret before it.
  private wholeSelection(element: Element): SourceSelection {
    const parent = element.parentNode!;
    const at = this.sourcePoint(
      parent,
      Array.prototype.indexOf.call(parent.childNodes, element),
    )!;
    return { anchor: at, focus: at, whole: element };
  }

  private readonly viewBoundary = (point: SourcePoint): Boundary | null => {
    if (!this.active()) {
      return sourceBoundary(point);
    }
    if (!point.element) {
      return null;
    }
    return this.projection!.point(point);
  };

  private readonly restore = (selection: SourceSelection | null) => {
    if (!selection) {
      return;
    }
    this.desired = selection;
    if (this.depth || this.composing) {
      return;
    }
    const whole = this.shown(selection.whole);
    if (whole) {
      const around = document.createRange();
      around.selectNode(whole);
      window.getSelection()!.removeAllRanges();
      window.getSelection()!.addRange(around);
      this.desired = null;
      return;
    }
    const a = this.viewBoundary(selection.anchor);
    const b = this.viewBoundary(selection.focus);
    if (a && b) {
      window.getSelection()!.setBaseAndExtent(a[0], a[1], b[0], b[1]);
      this.desired = null;
    }
  };

  private flush(records: MutationRecord[]) {
    this.queued = this.queued.concat(records);
    if (!this.active() || this.composing) {
      return;
    }
    records = this.queued;
    this.queued = [];
    const selection = this.readSelection();
    this.projection!.update(records, selection);
    this.restore(selection);
  }

  private readonly bind = <T extends Element>(
    view: T,
    original: Element,
    start: number,
    end: number,
  ): T => {
    this.mappings.set(view, { source: original, start, end });
    const nodes = [view as Element].concat(
      Array.from(view.querySelectorAll("[data-odr-id], [data-odr-source-id]")),
    );
    nodes.forEach((n) => {
      const id =
        n.getAttribute("data-odr-id") || n.getAttribute("data-odr-source-id");
      if (!id) {
        return;
      }
      const model = this.address(id);
      if (model) {
        const from = model === original ? 0 : offsetIn(original, model, 0);
        this.mappings.set(n, {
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
  };

  /// The run of @p paragraph whose text meets @p run, the one before it if
  /// both do. One in a link does not count: a browser writes beside that.
  private besideIn(
    paragraph: Element,
    run: Element,
  ): { run: Element; before: boolean } | null {
    const runs = Array.from(
      paragraph.querySelectorAll("x-s[data-odr-source-id]"),
    ).filter(
      (n) => n === run || (this.mappings.has(n) && n.textContent !== ""),
    );
    const at = runs.indexOf(run);
    const meets = (other: Element | undefined, before: boolean) => {
      if (!other || other.closest("a")) {
        return false;
      }
      const gap = document.createRange();
      gap.setStartAfter(before ? other : run);
      gap.setEndBefore(before ? run : other);
      const held = gap.cloneContents();
      return held.textContent === "" && !held.querySelector("br,img,svg");
    };
    if (meets(runs[at - 1], true)) {
      return { run: runs[at - 1], before: true };
    }
    return meets(runs[at + 1], false)
      ? { run: runs[at + 1], before: false }
      : null;
  }

  /// Selects @p start to @p end of the source's @p run where one fragment shows
  /// all of it, for the browser to write over.
  private readonly selectInFragment = (
    run: Element,
    start: number,
    end: number,
  ): boolean => {
    const id = run.getAttribute("data-odr-id");
    const view = this.context
      .findAll(`x-s[data-odr-source-id="${id}"]`)
      .find((n) => {
        const record = this.mappings.get(n);
        return (
          record?.source === run &&
          record.start <= start &&
          record.end >= end &&
          !n.closest(".odr-pagination-pending")
        );
      });
    if (!view) {
      return false;
    }
    const from = this.mappings.get(view)!.start;
    const r = range(textMap(view), start - from, end - from);
    const s = window.getSelection()!;
    s.setBaseAndExtent(
      r.startContainer,
      r.startOffset,
      r.endContainer,
      r.endOffset,
    );
    return true;
  };

  private readonly compositionStart = (): boolean => {
    if (!this.active() || this.composing) {
      return false;
    }
    const s = this.context.selection();
    const node = s?.anchorNode;
    const element =
      node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
    let run = element?.closest("x-s[data-odr-source-id]");
    let record = run && this.mappings.get(run);
    if (!run || !record) {
      return false;
    }
    const paragraph = run.closest("x-p");
    let empty = record.source.textContent === "";
    if (empty && paragraph && paragraph.textContent !== "") {
      // the browser writes into the text beside an empty run
      const beside = this.besideIn(paragraph, run);
      if (beside !== null) {
        run = beside.run;
        record = this.mappings.get(run)!;
        empty = false;
        s!.collapse(run, beside.before ? run.childNodes.length : 0);
      }
    }
    let filler: HTMLBRElement | null = null;
    if (empty) {
      // it would write into the next paragraph, as an empty run holds no caret
      filler = document.createElement("br");
      run.textContent = "";
      run.appendChild(filler);
      s!.collapse(run, 0);
    }
    this.composing = {
      // a browser may still write beside the run, inside its paragraph
      view: empty && paragraph?.textContent === "" ? paragraph : run,
      paragraph,
      filler,
      source: record.source,
      prefix: record.source.textContent.slice(0, record.start),
      suffix: record.source.textContent.slice(record.end),
    };
    this.projection!.pause();
    return true;
  };

  private readonly compositionSync = () => {
    if (!this.composing) {
      return;
    }
    // a browser may take the run away with the last of its text
    const erased =
      !this.composing.view.isConnected && this.composing.paragraph?.isConnected;
    if (!this.composing.view.isConnected && !erased) {
      return;
    }
    const text = erased ? "" : this.composing.view.textContent;
    if (this.composing.filler && text !== "") {
      this.composing.filler.remove();
    }
    const value = this.composing.prefix + text + this.composing.suffix;
    if (this.composing.source.textContent !== value) {
      this.composing.source.textContent = value;
    }
    this.mappings.get(this.composing.view)!.end =
      this.composing.prefix.length + text.length;
  };

  start() {
    this.context.own(() => this.observer.disconnect());
    this.parts.documentView = {
      source: this.source,
      active: this.active,
      textMap,
      boundary,
      range,
      offsetIn,
      bind: this.bind,
      mapping: (node) => this.mappings.get(node),
      sourcePoint: this.sourcePoint,
      sourceBoundary,
      viewPoint: this.viewBoundary,
      capture: this.readSelection,
      restore: this.restore,
      connect: (renderer) => {
        this.projection = renderer;
        this.source.querySelectorAll("[data-odr-id]").forEach((node) => {
          this.elements.set(node.getAttribute("data-odr-id")!, node);
        });
        this.observer.observe(this.source, {
          subtree: true,
          childList: true,
          characterData: true,
          attributes: true,
        });
      },
      begin: () => {
        ++this.depth;
      },
      end: () => {
        if (--this.depth === 0) {
          this.flush(this.observer.takeRecords());
          if (this.desired) {
            this.restore(this.desired);
          }
        }
      },
      discardRecords: () => {
        this.observer.takeRecords();
        this.queued = [];
      },
      select: (r) => {
        this.restore({
          anchor: this.sourcePoint(r.startContainer, r.startOffset)!,
          focus: this.sourcePoint(r.endContainer, r.endOffset)!,
        });
      },
      /// Selects the source's @p element whole.
      selectWhole: (element) => {
        this.restore(this.wholeSelection(element));
      },
      shown: this.shown,
      /// See `reach` of `pagination.js`.
      reach: (element, offset) => this.projection!.reach(element, offset),
      inputRange: (r) => {
        if (!this.active()) {
          return r;
        }
        let whole = this.wholeIn(r);
        const held = whole ? null : this.selectedWhole();
        if (held) {
          // a browser may state the text around what is selected
          const stated = document.createRange();
          stated.setStart(r.startContainer, r.startOffset);
          stated.setEnd(r.endContainer, r.endOffset);
          if (!stated.collapsed && stated.intersectsNode(held)) {
            whole = held;
          }
        }
        if (whole) {
          const around = document.createRange();
          around.selectNode(this.mappings.get(whole)!.source);
          return around;
        }
        const a = sourceBoundary(
          this.sourcePoint(r.startContainer, r.startOffset),
        );
        const b = sourceBoundary(this.sourcePoint(r.endContainer, r.endOffset));
        if (!a || !b) {
          return null;
        }
        const result = document.createRange();
        result.setStart(a[0], a[1]);
        result.setEnd(b[0], b[1]);
        return result;
      },
      caretBeside: this.caretBeside,
      selectInFragment: this.selectInFragment,
      compositionStart: this.compositionStart,
      compositionSync: this.compositionSync,
      isComposing: () => this.composing !== null,
      /// @p settled where the source holds the final text already.
      compositionEnd: (settled) => {
        if (!this.composing) {
          return;
        }
        if (!settled) {
          this.compositionSync();
        }
        const selection = this.readSelection();
        this.composing = null;
        this.desired = selection;
        this.flush(this.observer.takeRecords());
      },
    };
  }
}

define({
  name: "document-view",
  install(context) {
    if (context.find(".odr-pagination-original")) {
      new SourceView(context).start();
    }
  },
});
