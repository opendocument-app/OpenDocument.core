// A document in the DOM: what the scripts install into it, and what ends with
// it. See `docs/design/page-lifecycle.md`.

import type { Odr } from "../page-api";
import type { KeyClass, Page, PageEvents, Parts } from "./odr.ts";
import { Port } from "./port.ts";

/// The class of a document's root, which the shipped rules hang on.
export const ROOT = "odr-document";

/// Ends what it was answered for. A second call does nothing.
export type Stop = () => void;

type Callback = Extract<keyof Odr, `on${string}`>;

/// What a script offers a document. `install` looks for the markup it needs,
/// and leaves a document without it alone.
export interface Feature {
  name: string;
  install(context: Context): void;
}

function setOrRemove(element: Element, name: string, value: string | null) {
  if (value === null) {
    element.removeAttribute(name);
  } else {
    element.setAttribute(name, value);
  }
}

let contexts = 0;

/// One document. A feature registers here what must not outlive it.
export class Context {
  /// Tells the document apart in what a page has one of, such as the names of
  /// its highlights.
  readonly id = ++contexts;
  readonly root: HTMLElement;
  /// What the host calls.
  readonly api: Page;
  /// The same for the scripts, which keep its members after destroy: the one
  /// that called the host back goes on.
  inner: Page;
  /// What the features share beside it.
  readonly parts = {} as Parts;

  private readonly registry: Registry;
  private readonly given: string[];
  private readonly cleanups = new Set<Stop>();
  private readonly kept = new WeakMap<Element, Set<string>>();
  /// Whether `destroy` ran, for what a promise still brings.
  ended = false;
  private shownIn: Port | null = null;

  constructor(root: HTMLElement, api: Page, registry: Registry) {
    this.registry = registry;
    this.root = root;
    this.api = this.inner = api;
    // a render states it, so that a page without scripts is styled
    if (!root.classList.contains(ROOT)) {
      root.classList.add(ROOT);
      this.own(() => root.classList.remove(ROOT));
    }
    api.destroy = () => this.destroy();
    this.given = Object.keys(api);
  }

  /// What it shows in and scrolls with.
  get port(): Port {
    return this.shownIn || (this.shownIn = new Port(this));
  }

  /// Whether this is the document of the whole page, which has the hash and the
  /// height of the window to itself.
  get whole() {
    return this.root === document.body;
  }

  /// Whether the scripts take a class of key event, which `HtmlConfig` decides.
  takesKeys(name: KeyClass): boolean {
    const taken = this.root.getAttribute("data-odr-keyboard") || "";
    return taken.split(" ").indexOf(name) !== -1;
  }

  /// A selector of what is in the document, for the rules a script writes. It
  /// weighs what the one of the shipped rules does.
  scope(): string {
    if (this.whole) {
      return `.${ROOT} `;
    }
    this.setAttribute(this.root, "data-odr-document", String(this.id));
    return `[data-odr-document="${this.id}"] `;
  }

  /// @p clazz with the classes the rules of the document hang on, for what
  /// stands outside its root.
  styledBy(clazz: string): string {
    return Array.from(this.root.classList)
      .filter((name) => name.indexOf(ROOT) === 0)
      .concat(clazz)
      .join(" ");
  }

  /// The styles of the document that match @p selector.
  styles<T extends Element = HTMLStyleElement>(selector = "style"): T[] {
    const holder = this.whole
      ? document
      : this.root.closest(".odr-fragment") || this.root;
    return Array.from(holder.querySelectorAll<T>(selector));
  }

  /// What stands for the canvas around the document.
  get outer(): HTMLElement {
    return this.whole ? document.documentElement : this.root;
  }

  has(node: Node | null) {
    return this.root.contains(node);
  }

  /// Whether a press on @p target is about this document: one in it, or on the
  /// canvas around it.
  reaches(target: EventTarget | null) {
    return (
      this.whole ||
      !(target instanceof Node) ||
      this.root.contains(target) ||
      target.contains(this.root)
    );
  }

  /// Whether a key, or a copy, is this document's: the focus is in it, or
  /// nowhere and it is the one last used.
  hasKeys(event: Event) {
    const target = event.target;
    return (
      this.whole ||
      (target instanceof Node && this.root.contains(target)) ||
      (this.reaches(target) && this.registry.lastUsed() === this)
    );
  }

  listenToKeys(
    listener: (event: KeyboardEvent) => void,
    options?: AddEventListenerOptions | boolean,
  ): Stop {
    return this.listen(
      document,
      "keydown",
      (event) => {
        if (this.hasKeys(event)) {
          listener(event);
        }
      },
      options,
    );
  }

  /// The selection of the window, null where another document holds it.
  selection(): Selection | null {
    const selection = window.getSelection();
    return selection === null ||
      this.whole ||
      selection.anchorNode === null ||
      (this.has(selection.anchorNode) && this.has(selection.focusNode))
      ? selection
      : null;
  }

  /// Leaves nothing selected in the document.
  deselect() {
    const selection = this.selection();
    if (selection !== null) {
      selection.removeAllRanges();
    }
  }

  find<T extends Element = HTMLElement>(selector: string): T | null {
    return this.root.querySelector<T>(selector);
  }

  findAll<T extends Element = HTMLElement>(selector: string): T[] {
    return Array.from(this.root.querySelectorAll<T>(selector));
  }

  /// Runs @p cleanup on destroy, or now where that is over. The answer runs it
  /// earlier.
  own(cleanup: Stop): Stop {
    if (this.ended) {
      cleanup();
      return () => {};
    }
    const stop = () => {
      if (this.cleanups.delete(stop)) {
        cleanup();
      }
    };
    this.cleanups.add(stop);
    return stop;
  }

  listen<T extends keyof WindowEventMap>(
    target: Window,
    type: T,
    listener: (event: WindowEventMap[T]) => void,
    options?: AddEventListenerOptions | boolean,
  ): Stop;
  listen<T extends keyof DocumentEventMap>(
    target: Document,
    type: T,
    listener: (event: DocumentEventMap[T]) => void,
    options?: AddEventListenerOptions | boolean,
  ): Stop;
  listen<T extends keyof HTMLElementEventMap>(
    target: HTMLElement,
    type: T,
    listener: (event: HTMLElementEventMap[T]) => void,
    options?: AddEventListenerOptions | boolean,
  ): Stop;
  listen(
    target: VisualViewport | FontFaceSet,
    type: string,
    listener: () => void,
  ): Stop;
  listen(
    target: EventTarget,
    type: string,
    listener: (event: any) => void,
    options?: AddEventListenerOptions | boolean,
  ): Stop {
    if (this.ended) {
      return () => {};
    }
    target.addEventListener(type, listener, options);
    return this.own(() => {
      target.removeEventListener(type, listener, options);
    });
  }

  timeout(work: () => void, delay: number): Stop {
    if (this.ended) {
      return () => {};
    }
    const id = setTimeout(() => {
      stop();
      work();
    }, delay);
    const stop = this.own(() => clearTimeout(id));
    return stop;
  }

  frame(work: () => void): Stop {
    if (this.ended) {
      return () => {};
    }
    const id = requestAnimationFrame(() => {
      stop();
      work();
    });
    const stop = this.own(() => cancelAnimationFrame(id));
    return stop;
  }

  /// States @p property inline on @p element; destroy puts back what was there.
  setStyle(element: HTMLElement, property: string, value: string) {
    if (this.ended) {
      return;
    }
    this.keep(element, property, () => {
      const stated = element.style.getPropertyValue(property);
      const priority = element.style.getPropertyPriority(property);
      return () => {
        element.style.setProperty(property, stated, priority);
        if (element.getAttribute("style") === "") {
          element.removeAttribute("style");
        }
      };
    });
    element.style.setProperty(property, value);
  }

  /// Sets @p name on @p element, or removes it for null; destroy puts back what
  /// was there.
  setAttribute(element: Element, name: string, value: string | null) {
    if (this.ended) {
      return;
    }
    this.keep(element, `[${name}]`, () => {
      const stated = element.getAttribute(name);
      return () => {
        setOrRemove(element, name, stated);
      };
    });
    setOrRemove(element, name, value);
  }

  /// Owns what @p read answers, the first time for @p key of @p element.
  private keep(element: Element, key: string, read: () => Stop) {
    let keys = this.kept.get(element);
    if (keys === undefined) {
      this.kept.set(element, (keys = new Set()));
    }
    if (!keys.has(key)) {
      keys.add(key);
      this.own(read());
    }
  }

  /// Tells the other features, from the root up.
  dispatch<T extends keyof PageEvents>(
    type: T,
    detail: PageEvents[T]["detail"],
  ) {
    this.root.dispatchEvent(new CustomEvent(type, { bubbles: true, detail }));
  }

  /// Calls the host back, where it listens.
  emit<K extends Callback>(
    name: K,
    ...args: Parameters<NonNullable<Odr[K]>>
  ): void {
    const callback = this.api[name] as ((...args: unknown[]) => void) | null;
    if (!this.ended && typeof callback === "function") {
      callback.apply(this.api, args);
    }
  }

  /// Runs every cleanup, the last first, and takes the features' members off
  /// `api`. Throws the first error of a cleanup once all ran.
  destroy() {
    if (this.ended) {
      return;
    }
    this.ended = true;
    const errors: unknown[] = [];
    Array.from(this.cleanups)
      .reverse()
      .forEach((stop) => {
        try {
          stop();
        } catch (error) {
          errors.push(error);
        }
      });
    this.inner = Object.defineProperties(
      {},
      Object.getOwnPropertyDescriptors(this.api),
    ) as Page;
    Object.keys(this.api).forEach((key) => {
      if (this.given.indexOf(key) === -1 && !/^on[A-Z]/.test(key)) {
        delete (this.api as unknown as Record<string, unknown>)[key];
      }
    });
    if (errors.length > 0) {
      throw errors[0];
    }
  }
}

/// What a feature makes for one document. Its fields are the feature's state.
export class Installed {
  readonly context: Context;

  constructor(context: Context) {
    this.context = context;
  }

  get api(): Page {
    return this.context.inner;
  }

  get parts(): Parts {
    return this.context.parts;
  }
}

/// A piece of a feature with state of its own. The others are on @p owner.
export class Part<Owner extends Installed> extends Installed {
  readonly owner: Owner;

  constructor(owner: Owner) {
    super(owner.context);
    this.owner = owner;
  }
}

/// The features the scripts defined, and the documents they are in.
export class Registry {
  private readonly features: Feature[] = [];
  private readonly contexts = new Set<Context>();
  private used: Context | null = null;

  /// The document the reader pressed or focused last, else the first.
  lastUsed(): Context | undefined {
    return this.used || this.contexts.values().next().value;
  }

  /// A document that is there already takes the feature at once. A script that
  /// runs again changes nothing.
  define(feature: Feature) {
    if (this.features.some((known) => known.name === feature.name)) {
      return;
    }
    this.features.push(feature);
    this.contexts.forEach((context) => feature.install(context));
  }

  create(root: HTMLElement, api: Page): Context {
    this.contexts.forEach((other) => {
      if (other.root.contains(root) || root.contains(other.root)) {
        throw new Error("the root is in a document already, or around one");
      }
    });
    const context = new Context(root, api, this);
    this.contexts.add(context);
    // the last to run, once every feature has let go of the root
    context.own(() => {
      this.contexts.delete(context);
      if (this.used === context) {
        this.used = null;
      }
    });
    const use = () => {
      this.used = context;
    };
    context.listen(root, "pointerdown", use, true);
    context.listen(root, "focusin", use, true);
    try {
      this.features.forEach((feature) => {
        // a callback of the one before may have ended it
        if (!context.ended) {
          feature.install(context);
        }
      });
    } catch (error) {
      try {
        context.destroy();
      } catch {
        // what failed first is what the caller hears of
      }
      throw error;
    }
    return context;
  }
}
