// What a host hears: the callbacks, and why an edit was refused.

import { type Refusal, odr } from "../odr.ts";
import type { EditRefusedDetail, EditRefusedReason, Odr } from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { EditingMode } from "./editing.ts";

/// The callbacks that take one detail.
type HostCallback = Exclude<
  Extract<keyof Odr, `on${string}`>,
  "onError" | "onZoomChange"
>;

type HostDetail<K extends HostCallback> = Parameters<NonNullable<Odr[K]>>[0];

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

export class Host extends Part<EditingMode> {
  private lastRefusal: { key: string; at: number } | null = null;

  // The codes are `odr::ErrorCode`, written into the page ahead of this
  // script, or into the fragment. The message stays here: it is for a console,
  // and nothing in this library is localised.
  readonly codes = (this.api.errorCodes =
    this.stated() || this.api.errorCodes || odr.errorCodes || {});

  private stated(): Record<string, number> | null {
    const element = this.context.find("script.odr-error-codes");
    return element === null ? null : JSON.parse(element.textContent || "{}");
  }

  /// Falls back to `readOnly` for a reason no script here states.
  refusal(reason: EditRefusedReason) {
    const known = Object.prototype.hasOwnProperty.call(messages, reason)
      ? reason
      : "readOnly";
    return { code: this.codes[known] || 0, message: messages[known] };
  }

  fire<K extends HostCallback>(name: K, event: HostDetail<K>) {
    if (typeof this.api[name] === "function") {
      (this.api[name] as (event: HostDetail<K>) => void)(event);
    }
  }

  /// Reports a refused edit, dropping a repeat of the same one within two
  /// seconds: four taps on a locked cell are one snackbar. @p detail is how
  /// the format addresses it. Painting it is the editor's.
  readonly refuse = (reason: EditRefusedReason, detail: Refusal | null) => {
    const refused = this.refusal(reason);
    const key = `${reason}:${JSON.stringify(detail || null)}`;
    const now = Date.now();
    if (
      this.lastRefusal !== null &&
      this.lastRefusal.key === key &&
      now - this.lastRefusal.at < 2000
    ) {
      return;
    }
    this.lastRefusal = { key, at: now };
    const event: EditRefusedDetail = Object.assign(
      {
        reason,
        code: refused.code,
        message: refused.message,
      },
      detail,
    );
    this.fire("onEditRefused", event);
  };

  start() {
    // what the host has set stays
    const callbacks: Partial<Odr> = {
      onError(code, message) {
        console.error(`error ${code} message ${message}`);
      },
      onEditRefused(event) {
        console.warn(`edit refused ${event.code}: ${event.message}`);
      },
      onEditModeChange(event) {
        console.log(`editing ${event.editing ? "on" : "off"}`);
      },
      onEditChange() {},
      onCellsStale() {},
      onSelectionChange() {},
    };
    const api = this.api as unknown as Record<string, unknown>;
    Object.keys(callbacks).forEach((name) => {
      api[name] = api[name] || callbacks[name as keyof Odr];
    });
  }
}
