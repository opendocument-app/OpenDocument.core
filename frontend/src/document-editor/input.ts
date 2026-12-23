// What the reader types, deletes and pastes, turned into steps.

import { odr } from "../odr.ts";
import {
  gapOf,
  holdsContent,
  isCollapsed,
  rangeOf,
  samePlace,
  selectedWhole,
} from "./caret.ts";
import type { Place, Span } from "./caret.ts";
import {
  beforeComposed,
  finishComposition,
  onCompositionEnd,
  onCompositionStart,
  onInput,
  recordWritten,
} from "./composition.ts";
import { extendForDelete, extending } from "./deleting.ts";
import {
  breakLineAt,
  followsField,
  precedesField,
  replaceRange,
  restore,
  splitAt,
} from "./edits.ts";
import { aligning, format, toggle, toggling } from "./format.ts";
import { removeWhole } from "./gestures.ts";
import { perform } from "./history.ts";
import { setParagraphList } from "./list-changes.ts";
import { listShortcut, shiftLevels } from "./list-gestures.ts";
import { isBare, listOf } from "./lists.ts";
import { applyPending, dropPending, pendingApplies } from "./marks.ts";
import { outOfScope, refuse, root, runsOf, withView } from "./model.ts";
import { state } from "./state.ts";

// Every edit is one of two shapes: a range replaced by some text, or a
// paragraph split where the caret sits. `text` reads what to put in.
const replacing: Record<string, (event: InputEvent) => string> = {
  insertText: odr.editing.insertedText,
  insertReplacementText: odr.editing.insertedText,
  deleteContent: empty,
  deleteContentBackward: empty,
  deleteContentForward: empty,
  deleteByCut: empty,
  deleteWordBackward: empty,
  deleteWordForward: empty,
  deleteSoftLineBackward: empty,
  deleteSoftLineForward: empty,
  deleteHardLineBackward: empty,
  deleteHardLineForward: empty,
  deleteEntireSoftLine: empty,
};

function empty() {
  return "";
}

function onBeforeInput(event: InputEvent) {
  if (!event.cancelable || /Composition/.test(event.inputType)) {
    beforeInput(event);
    return;
  }
  withView(() => {
    beforeInput(event);
  });
  if (event.defaultPrevented) {
    revealCaret();
  }
}

/// Scrolls as far as the caret needs: the browser does so only for text it
/// writes itself. A selection may end far from what the reader looks at.
function revealCaret() {
  const selection = window.getSelection()!;
  if (!selection.isCollapsed || selection.rangeCount === 0) {
    return;
  }
  const caret = document.createRange();
  caret.setStart(selection.focusNode!, selection.focusOffset);
  const node = caret.startContainer;
  // an empty line has no rect of its own
  const measured =
    caret.getClientRects().length > 0
      ? caret
      : node.nodeType === 1
        ? (node as Element)
        : node.parentElement!;
  const rect = odr.getViewportRect
    ? odr.getViewportRect(measured)!
    : measured.getBoundingClientRect();
  // an on-screen keyboard shrinks only the visual viewport
  const shown = window.visualViewport;
  const top = shown ? shown.offsetTop : 0;
  const left = shown ? shown.offsetLeft : 0;
  const bottom = top + (shown ? shown.height : window.innerHeight);
  const right = left + (shown ? shown.width : window.innerWidth);
  const x = past(rect.left, rect.right, left, right);
  const y = past(rect.top, rect.bottom, top, bottom);
  if (x !== 0 || y !== 0) {
    window.scrollBy({ left: x, top: y, behavior: "instant" });
  }
}

/// How far @p from to @p to lies outside @p start to @p end, signed.
function past(from: number, to: number, start: number, end: number) {
  return from < start ? from - start : Math.max(0, to - end);
}

function beforeInput(event: InputEvent) {
  // what the browser wrote before this is a gesture of its own
  recordWritten();
  state.gesture += 1;
  const type = event.inputType;
  const at = rangeOf(event);

  if (!odr.editing.isEnabled()) {
    refuse(event, "readOnly", at);
    return;
  }

  if (type === "historyUndo" || type === "historyRedo") {
    event.preventDefault();
    if (type === "historyUndo") {
      odr.editing.undo();
    } else {
      odr.editing.redo();
    }
    return;
  }

  // the browser writes these itself, and the `input` after it is recorded;
  // WebKit may let a composition be cancelled, but it is not an edit we own
  if (!event.cancelable || /Composition/.test(type)) {
    beforeComposed(event, at);
    return;
  }

  // a selected object goes with a delete and takes no text; alone in its
  // paragraph it has no run to name it by
  const alone =
    at === null ||
    (at.lineBreak === undefined &&
      at.boundary !== true &&
      at.start.run === null &&
      samePlace(at.start, at.end));
  const whole = alone ? selectedWhole() : null;
  if (at === null || whole !== null) {
    if (whole !== null) {
      event.preventDefault();
      if (/^delete/.test(type)) {
        removeWhole(whole);
      }
      return;
    }
    refuse(event, "range", at);
    return;
  }

  if (type === "insertParagraph") {
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    // Enter in an empty item ends the list there, as Word does
    if (isCollapsed(at) && isBare(at.start.paragraph)) {
      event.preventDefault();
      const paragraph = at.start.paragraph;
      // a nested one goes a level higher first
      if (listOf(paragraph)!.level > 0) {
        shiftLevels([paragraph], -1, at);
        return;
      }
      perform(setParagraphList(paragraph, null));
      restore({ paragraph, run: null, offset: 0 });
      return;
    }
    const split = splitAt(at);
    if (split === null) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    restore(split);
    return;
  }

  if (type === "insertLineBreak") {
    if (outOfScope(at)) {
      refuse(event, "outOfScope", at);
      return;
    }
    const broken = breakLineAt(at);
    if (broken === null) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    restore(broken);
    return;
  }

  if (type === "insertFromPaste") {
    const pasted = event.dataTransfer
      ? event.dataTransfer.getData("text/plain")
      : null;
    if (pasted === null) {
      refuse(event, "unsupportedEdit", at);
      return;
    }
    // several lines open paragraphs
    if (
      outOfScope(at) ||
      (odr.editing.scope() === "paragraph" && /[\r\n]/.test(pasted))
    ) {
      refuse(event, "outOfScope", at);
      return;
    }
    if (!paste(at, pasted)) {
      refuse(event, "range", at);
      return;
    }
    event.preventDefault();
    return;
  }

  const property = toggling[type];
  if (property !== undefined) {
    // the browser's own mark is never taken
    event.preventDefault();
    // a chord is the shortcuts class, and a host may keep it
    if (!odr.takesKeys("shortcuts")) {
      return;
    }
    // The host draws no button for a key, so it cannot offer less here.
    // The chord keeps the gate `format` no longer carries.
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    toggle(property, at);
    return;
  }

  const alignment = aligning[type];
  if (alignment !== undefined) {
    event.preventDefault();
    if (!odr.takesKeys("shortcuts")) {
      return;
    }
    if (odr.editing.scope() === "paragraph") {
      refuse(event, "outOfScope", at);
      return;
    }
    format({ align: alignment }, at);
    return;
  }

  const text = replacing[type];
  if (text === undefined) {
    refuse(event, "unsupportedEdit", at);
    return;
  }

  // Backspace at the start of an item takes its marker away first
  const opening = at.start.paragraph;
  if (
    type === "deleteContentBackward" &&
    isCollapsed(at) &&
    opening !== null &&
    listOf(opening) !== null &&
    (at.start.run === null ||
      (at.start.offset === 0 &&
        runsOf(opening)[0] === at.start.run &&
        !holdsContent(gapOf(opening, null, at.start.run))))
  ) {
    event.preventDefault();
    perform(setParagraphList(opening, null));
    restore(at.start);
    return;
  }

  const covering =
    extending[type] === undefined ? at : extendForDelete(at, extending[type]);
  if (covering === null) {
    // nothing to take: the key does nothing rather than being refused
    event.preventDefault();
    return;
  }
  // a delete at a paragraph's start reaches into the one before it
  if (outOfScope(covering)) {
    refuse(event, "outOfScope", at);
    return;
  }

  const caret = typeOver(covering, text(event), at);
  if (caret === null) {
    refuse(event, "range", at);
    return;
  }
  event.preventDefault();
  restore((type === "insertText" && listShortcut(caret)) || caret);
}

/// Writes @p typed over @p covering, in the style marked at @p at for the
/// next character; the caret after it, null where the range refuses it.
export function typeOver(
  covering: Span,
  typed: string,
  at: Span,
): Place | null {
  const caret = replaceRange(covering, typed);
  if (caret === null || typed === "" || !pendingApplies(at)) {
    return caret;
  }
  // the gate may have narrowed since the mark was set
  if (odr.editing.scope() === "paragraph") {
    dropPending();
    return caret;
  }
  return applyPending(caret, typed);
}

/// A paste is its lines: the first replaces the selection, each one after
/// it opens a paragraph.
function paste(at: Span, pasted: string) {
  const lines = pasted.split(/\r\n|\r|\n/);
  // refused before anything changes
  if (
    lines.length > 1 &&
    ((lines[0] === "" && followsField(at.start)) ||
      // the first split puts the field at the head of the next line
      (lines.slice(1, -1).indexOf("") !== -1 && precedesField(at.end)))
  ) {
    return false;
  }
  let caret = replaceRange(at, lines[0]);
  if (caret === null) {
    return false;
  }
  for (let i = 1; i < lines.length; ++i) {
    caret = splitAt({ start: caret, end: caret });
    if (caret !== null && lines[i] !== "") {
      caret = replaceRange({ start: caret, end: caret }, lines[i]);
    }
    if (caret === null) {
      // the lines before this one stand; a host replays onto a fresh decode
      return false;
    }
  }
  restore(caret);
  return true;
}

export function listenToInput() {
  if (odr.documentView) odr.documentView.finishComposition = finishComposition;
  root.addEventListener("compositionstart", onCompositionStart);
  root.addEventListener("input", onInput);
  root.addEventListener("compositionend", onCompositionEnd);
  root.addEventListener("beforeinput", onBeforeInput);
}
