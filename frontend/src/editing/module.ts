// The page's wasm module.

import type { PageModule } from "../odr.ts";

declare global {
  interface Window {
    /// The factory of the page's wasm module, where the page carries it.
    createOdrPage?: () => Promise<PageModule>;
  }
}

// the page's wasm module, a promise once something asked for it
let module: Promise<PageModule> | null = null;
// V8 before Chrome 74 computes the module's sign extension wrong at times,
// and crashes on a build without it
const chrome = /\bChrome\/(\d+)\./.exec(navigator.userAgent);
const oldEngine = chrome !== null && Number(chrome[1]) < 74;

export function runsModule() {
  return !oldEngine && typeof window.createOdrPage === "function";
}

export function loadModule() {
  if (module === null && runsModule()) {
    module = window.createOdrPage!();
  }
  return module;
}
