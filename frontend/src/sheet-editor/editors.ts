// The editors of the page, one per sheet, and calls to each or to the one of
// the sheet the reader is in.

import { odr } from "../odr.ts";
import type { SheetEditor } from "./sheet.ts";

type CallName = Exclude<keyof SheetEditor, "sheet">;
type EditorCalls = {
  [K in CallName]: (
    ...args: Parameters<SheetEditor[K]>
  ) => ReturnType<SheetEditor[K]>;
};

/// In the order of the sheets.
export let editors: SheetEditor[] = [];

/// The editor of each table, one the page has taken out too.
export const editorOfTable = new WeakMap<HTMLElement, SheetEditor>();

export function setEditors(next: SheetEditor[]) {
  editors = next;
}

export function isIndex(value: number, end: number) {
  return Number.isInteger(value) && value >= 0 && value < end;
}

export function editorOf(index: number) {
  for (let i = 0; i < editors.length; ++i) {
    if (editors[i].index() === index) {
      return editors[i];
    }
  }
  return null;
}

/// The editor of the sheet the reader is in, which `odr.sheet` answers for.
export function active() {
  for (let i = 0; i < editors.length; ++i) {
    if (editors[i].sheet === odr.sheet) {
      return editors[i];
    }
  }
  return editors[0];
}

export function onEach<K extends CallName>(name: K) {
  return function (...args: Parameters<SheetEditor[K]>) {
    editors.forEach((editor) => {
      (editor as EditorCalls)[name](...args);
    });
  };
}

export function onActive<K extends CallName>(name: K) {
  return function (...args: Parameters<SheetEditor[K]>) {
    return (active() as EditorCalls)[name](...args);
  };
}

/// Has every sheet compute its formulas, or mark their results stale.
export const repaintAll = onEach("repaint");

/// Has every sheet read its formulas off the page, ahead of an edit that
/// moves what they name.
export const captureFormulas = onEach("captureFormulas");
