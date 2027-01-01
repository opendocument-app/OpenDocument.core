// What a document shows in: the window, or the element around its root that
// scrolls. Its edges are in the coordinates of the window.

import type { Context, Stop } from "./lifecycle.ts";

function scrollerAround(root: HTMLElement): HTMLElement | null {
  for (
    let at = root.parentElement;
    at !== null && at !== document.body && at !== document.documentElement;
    at = at.parentElement
  ) {
    if (/^(auto|scroll|overlay)$/.test(getComputedStyle(at).overflowY)) {
      return at;
    }
  }
  return null;
}

/// The width there is, as what is laid out to it last took it.
export class Room {
  private readonly port: Pick<Port, "bar">;
  private readonly read: () => number;
  private width = 0;
  private bar = 0;

  constructor(port: Pick<Port, "bar">, read: () => number) {
    this.port = port;
    this.read = read;
    this.take();
  }

  take() {
    this.width = this.read();
    this.bar = this.port.bar;
  }

  /// Whether it is another by now. What a scroll bar leaves as it goes does not
  /// count: laid out to it, the document would bring the bar back, and so on.
  get changed() {
    const more = this.read() - this.width;
    const freed = this.bar - this.port.bar;
    return more !== 0 && !(freed > 0 && Math.abs(more - freed) < 2);
  }
}

export class Port {
  /// Null for the window.
  readonly scroller: HTMLElement | null;
  private readonly context: Context;

  constructor(context: Context) {
    this.context = context;
    this.scroller = context.whole ? null : scrollerAround(context.root);
  }

  get left() {
    return this.scroller === null
      ? 0
      : this.scroller.getBoundingClientRect().left + this.scroller.clientLeft;
  }

  get top() {
    return this.scroller === null
      ? 0
      : this.scroller.getBoundingClientRect().top + this.scroller.clientTop;
  }

  get width() {
    return this.scroller === null
      ? window.innerWidth
      : this.scroller.clientWidth;
  }

  get height() {
    return this.scroller === null
      ? window.innerHeight
      : this.scroller.clientHeight;
  }

  get right() {
    return this.left + this.width;
  }

  get bottom() {
    return this.top + this.height;
  }

  /// The part of it on screen: a pinch zoom or an on-screen keyboard leaves
  /// less than the window.
  get shown() {
    const view = window.visualViewport;
    const top = view ? view.offsetTop : 0;
    const left = view ? view.offsetLeft : 0;
    const bottom = top + (view ? view.height : window.innerHeight);
    const right = left + (view ? view.width : window.innerWidth);
    return this.scroller === null
      ? { left, top, right, bottom }
      : {
          left: Math.max(left, this.left),
          top: Math.max(top, this.top),
          right: Math.min(right, this.right),
          bottom: Math.min(bottom, this.bottom),
        };
  }

  /// What the scroll bar of the scroller takes, with its borders.
  get bar() {
    return this.scroller === null
      ? 0
      : this.scroller.offsetWidth - this.scroller.clientWidth;
  }

  /// The width there is for the document, without a scroll bar.
  get room() {
    const parent = this.context.whole ? null : this.context.root.parentElement;
    if (parent === null) {
      return document.documentElement.clientWidth;
    }
    const style = getComputedStyle(parent);
    return (
      parent.clientWidth -
      (parseFloat(style.paddingLeft) || 0) -
      (parseFloat(style.paddingRight) || 0)
    );
  }

  /// The middle of what shows of that width.
  get middle() {
    const parent = this.context.whole ? null : this.context.root.parentElement;
    if (parent === null) {
      return Math.floor(document.documentElement.clientWidth / 2);
    }
    const box = parent.getBoundingClientRect();
    return Math.floor(
      (Math.max(this.left, box.left) + Math.min(this.right, box.right)) / 2,
    );
  }

  get scrollX() {
    return this.scroller === null ? window.scrollX : this.scroller.scrollLeft;
  }

  get scrollY() {
    return this.scroller === null ? window.scrollY : this.scroller.scrollTop;
  }

  scrollBy(x: number, y: number) {
    if (this.scroller === null) {
      window.scrollBy(x, y);
    } else {
      this.scroller.scrollLeft += x;
      this.scroller.scrollTop += y;
    }
  }

  scrollTo(options: ScrollToOptions) {
    (this.scroller ?? window).scrollTo(options);
  }

  /// As `scrollIntoView`, but what is around the scroller stays where it is.
  reveal(element: Element, options: ScrollIntoViewOptions) {
    const around: Stop[] = [];
    for (
      let at = this.scroller?.parentElement ?? null;
      at !== null;
      at = at.parentElement
    ) {
      const outer = at;
      const left = outer.scrollLeft;
      const top = outer.scrollTop;
      around.push(() => {
        outer.scrollLeft = left;
        outer.scrollTop = top;
      });
    }
    element.scrollIntoView(options);
    around.forEach((restore) => restore());
  }

  onScroll(listener: () => void): Stop {
    return this.scroller === null
      ? this.context.listen(window, "scroll", listener, { passive: true })
      : this.context.listen(this.scroller, "scroll", listener, {
          passive: true,
        });
  }

  /// The window changed its size, or a part of it the one it leaves the
  /// document.
  onResize(listener: () => void) {
    this.context.listen(window, "resize", listener);
    const parent = this.context.root.parentElement;
    if (
      !this.context.whole &&
      parent !== null &&
      typeof ResizeObserver === "function"
    ) {
      // in a frame, as a listener that changes the size again is an error
      let waiting = false;
      const observer = new ResizeObserver(() => {
        if (!waiting) {
          waiting = true;
          this.context.frame(() => {
            waiting = false;
            listener();
          });
        }
      });
      observer.observe(parent);
      if (this.scroller !== null && this.scroller !== parent) {
        observer.observe(this.scroller);
      }
      this.context.own(() => observer.disconnect());
    }
  }

  /// Keeps what @p layer, which covers the window, draws within the port.
  clip(layer: HTMLElement) {
    if (this.scroller !== null) {
      layer.style.clipPath = `inset(${this.top}px ${
        window.innerWidth - this.right
      }px ${window.innerHeight - this.bottom}px ${this.left}px)`;
    }
  }
}
