// What a host hears: the callbacks, and why an edit was refused.

import { odr } from "../odr.ts";
import type { Refusal } from "../odr.ts";
import type { EditRefusedDetail, EditRefusedReason, Odr } from "../../page-api";

/// The callbacks that take one detail.
type HostCallback = Exclude<
  Extract<keyof Odr, `on${string}`>,
  "onError" | "onZoomChange"
>;

type HostDetail<K extends HostCallback> = Parameters<NonNullable<Odr[K]>>[0];

const keyClasses = (
  document.body.getAttribute("data-odr-keyboard") || ""
).split(" ");

let lastRefusal: { key: string; at: number } | null = null;

// The codes are `odr::ErrorCode`, written into the page ahead of this
// script. The message stays here: it is for a console, and nothing in this
// library is localised.
export const codes = (odr.errorCodes = odr.errorCodes || {});
export const messages = {
  newLine: "a line break inside a paragraph is not supported",
  formula: "cell holds a formula",
  rich: "cell holds more than text",
  shapes: "cell holds a drawing",
  readOnly: "document cannot be edited",
  formulaInput: "typing a formula is not supported",
  unsupportedEdit: "this kind of edit is not supported",
  range: "an edit cannot reach over a picture or a table",
  unnameableEdit: "an edit landed where no operation can name it",
  outOfScope: "the edit reaches past what this page offers",
  sheetCut: "the sheet reaches past what this page renders",
  formulaInvalid: "the formula does not parse",
  array: "cell is part of an array formula",
  lastPage: "the last page cannot be removed",
  EditConflict: "another participant's edit took what this one changed",
};

/// Falls back to `readOnly` for a reason no script here states.
export function refusal(reason: EditRefusedReason) {
  const known = Object.prototype.hasOwnProperty.call(messages, reason)
    ? reason
    : "readOnly";
  return { code: codes[known] || 0, message: messages[known] };
}

odr.onError = function (code, message) {
  console.error(`error ${code} message ${message}`);
};
odr.onEditRefused = function (event) {
  console.warn(`edit refused ${event.code}: ${event.message}`);
};
odr.onEditModeChange = function (event) {
  console.log(`editing ${event.editing ? "on" : "off"}`);
};
odr.onEditChange = function () {};
odr.onCellsStale = function () {};
odr.onSelectionChange = function () {};

export function fire<K extends HostCallback>(name: K, event: HostDetail<K>) {
  if (typeof odr[name] === "function") {
    (odr[name] as (event: HostDetail<K>) => void)(event);
  }
}

/// Whether the scripts take a class of key event: `navigation` or
/// `shortcuts`. `HtmlConfig` decides.
odr.takesKeys = function (name) {
  return keyClasses.indexOf(name) !== -1;
};

/// Reports a refused edit, dropping a repeat of the same one within two
/// seconds: four taps on a locked cell are one snackbar. @p detail is how
/// the format addresses it. Painting it is the editor's.
export function refuse(reason: EditRefusedReason, detail: Refusal | null) {
  const refused = refusal(reason);
  const key = `${reason}:${JSON.stringify(detail || null)}`;
  const now = Date.now();
  if (
    lastRefusal !== null &&
    lastRefusal.key === key &&
    now - lastRefusal.at < 2000
  ) {
    return;
  }
  lastRefusal = { key, at: now };
  const event: EditRefusedDetail = Object.assign(
    {
      reason,
      code: refused.code,
      message: refused.message,
    },
    detail,
  );
  fire("onEditRefused", event);
}
