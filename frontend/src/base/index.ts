// What the other scripts of a page are built on, in a script of its own that
// comes ahead of them. They reach it through `../lifecycle.ts`.

import type { OdrCallbacks, OdrPage } from "../../page-api";
import type { Page } from "../odr.ts";
import { Installed, Part, Registry } from "./lifecycle.ts";
import type { Context, Feature } from "./lifecycle.ts";
import { Room } from "./port.ts";

export interface Base {
  registry: Registry;
  /// The document of a page core wrote, null where `autoStart` is off.
  home: Context | null;
  Installed: typeof Installed;
  Part: typeof Part;
  Room: typeof Room;
  define(feature: Feature): void;
  /// Says that @p script fills chunks of @p context.
  claim(script: Element, context: Context): void;
}

const odr = (window.odr ??= {} as OdrPage) as unknown as Page;

/// The api of a document the host creates: the callbacks it gave.
function apiWith(callbacks?: OdrCallbacks | null): Page {
  Object.keys(callbacks ?? {}).forEach((name) => {
    if (!/^on[A-Z]/.test(name)) {
      throw new TypeError(`no such callback: ${name}`);
    }
  });
  return { ...callbacks } as unknown as Page;
}

function open(): Base {
  const registry = new Registry();
  /// Whose chunk a script on its way fills.
  const scripts = new WeakMap<Element, Context>();
  odr.create = (root, callbacks) => {
    if (!(root instanceof HTMLElement)) {
      throw new TypeError("the root is no element");
    }
    return registry.create(root, apiWith(callbacks)).api;
  };
  // A chunk script knows `window.odr` alone. One that comes after its document
  // was destroyed fills nothing.
  const waiting = () => {
    const script = document.currentScript;
    const context = (script && scripts.get(script)) ?? base.home;
    return context === null || context.ended
      ? undefined
      : context.parts.chunkScripts;
  };
  odr.chunks = {
    fill(index: number | string, html: string) {
      const scripts = waiting();
      if (scripts !== undefined) {
        scripts.fill(index, html);
      }
    },
    text(byKey: Record<string, string>) {
      const scripts = waiting();
      if (scripts !== undefined) {
        scripts.text(byKey);
      }
    },
  } as Page["chunks"];
  const base: Base = {
    registry,
    home: null,
    Installed,
    Part,
    Room,
    define: (feature) => registry.define(feature),
    claim: (script, context) => scripts.set(script, context),
  };
  if (odr.autoStart !== false) {
    base.home = registry.create(document.body, odr);
  }
  return base;
}

window.odrFrontend ??= open();
