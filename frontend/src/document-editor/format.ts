// The style of what is selected: reading it, changing it, and the frame boxes
// of a slide.

import { odr } from "../odr.ts";
import type {
  Alignment,
  FormatKey,
  FormatStyle,
  ListType,
  SelectionStyle,
  ToggleProperty,
} from "../../page-api";
import {
  root,
  modelRoot,
  viewAdapter,
  withView,
  selectSource,
  paragraphOf,
  runsOf,
  indentOf,
  offers,
  pixels,
  centimetres,
  outOfScope,
  refuse,
  FIXED_LENGTH,
  pages,
  selectedPage,
} from "./model.ts";
import {
  isCollapsed,
  samePlace,
  pointIn,
  placeCaret,
  selectRange,
  pictureOf,
  rangeOf,
  coversOnlyText,
  paragraphsBetween,
  selectedWhole,
  selectWhole,
  selectedIn,
} from "./caret.ts";
import type { Place, RunPlace, Span } from "./caret.ts";
import {
  isOrdered,
  topListOf,
  definitionOf,
  styleNameOf,
  listOf,
  definitionFor,
  deepestFor,
  setParagraphList,
  enterList,
  paragraphsOfList,
  listStartOf,
  listLabelOf,
  setListLabel,
  setListStart,
} from "./lists.ts";
import type { LevelLabel, ParagraphList } from "./lists.ts";
import {
  setRunText,
  insertRun,
  setRunStyle,
  setParagraphStyle,
  alignments,
  styleOf,
  alignOf,
  boxProperties,
  setFrameBox,
  shownOf,
  copyKey,
} from "./steps.ts";
import type {
  Box,
  BoxKey,
  ParagraphStyle,
  ShownTextStyle,
  TextKey,
  TextStyle,
} from "./steps.ts";
import { perform, merged } from "./session.ts";
import {
  restore,
  finishComposition,
  recordWritten,
  typeOver,
} from "./input.ts";
import { tableGesture } from "./start.ts";
import { state } from "./state.ts";

// ------------------------------------------------------------- formatting

// the properties `setTextStyle` carries (`docs/design/document-editing.md`)
export const properties: TextKey[] = [
  "bold",
  "italic",
  "underline",
  "strikethrough",
  "highlight",
  "color",
  "size",
  "font",
  "position",
];

type TextToggle = "bold" | "italic" | "underline" | "strikethrough";

// the properties a toggle flips
const toggles: string[] = ["bold", "italic", "underline", "strikethrough"];

// the toggles that make a list, and the `list` each states
const listTypes: Record<string, ListType> = {
  orderedList: "ordered",
  unorderedList: "unordered",
};

// the toggles that raise or lower the text, and the `position` each states
const positions: Record<string, "super" | "sub"> = {
  superscript: "super",
  subscript: "sub",
};

// the input types a chord raises, and the property each one toggles
export const toggling: Record<string, ToggleProperty> = {
  formatBold: "bold",
  formatItalic: "italic",
  formatUnderline: "underline",
  formatStrikeThrough: "strikethrough",
  formatSuperscript: "superscript",
  formatSubscript: "subscript",
};

// the input types an alignment chord raises, and the value each one states
export const aligning: Record<string, Alignment> = {
  formatJustifyLeft: "left",
  formatJustifyCenter: "center",
  formatJustifyRight: "right",
  formatJustifyFull: "justify",
};

/// What @p runs agree on: a key per property with one value across them,
/// and none where they differ.
function summaryOf(runs: HTMLElement[]) {
  const result: Partial<ShownTextStyle> = {};
  if (runs.length === 0) {
    return result;
  }
  const styles: ShownTextStyle[] = [];
  for (let i = 0; i < runs.length; ++i) {
    styles.push(styleOf(runs[i]));
  }
  for (let p = 0; p < properties.length; ++p) {
    const key = properties[p];
    let agreed = true;
    for (let j = 1; j < styles.length && agreed; ++j) {
      agreed = styles[j][key] === styles[0][key];
    }
    if (agreed) {
      copyKey(result, styles[0], key);
    }
  }
  return result;
}

/// Every run of the view in document order.
function allRuns() {
  return Array.from(
    modelRoot().querySelectorAll<HTMLElement>("x-s[data-odr-id]"),
  );
}

function runsBetween(from: HTMLElement, to: HTMLElement) {
  const all = allRuns();
  const note = from.closest("x-annotation");
  return all
    .slice(all.indexOf(from), all.indexOf(to) + 1)
    .filter((run) => run.closest("x-annotation") === note);
}

const numberFormats: string[] = [
  "decimal",
  "decimal_zero",
  "letter_lower",
  "letter_upper",
  "roman_lower",
  "roman_upper",
];

/// Whether @p label is `{format}` of a number format or `{bullet}` of a
/// glyph.
function knownLabel(label: LevelLabel | undefined) {
  if (label === null || typeof label !== "object") {
    return false;
  }
  const keys = Object.keys(label);
  return (
    keys.length === 1 &&
    (keys[0] === "format"
      ? numberFormats.indexOf(label.format!) !== -1
      : keys[0] === "bullet" &&
        typeof label.bullet === "string" &&
        label.bullet !== "")
  );
}

/// The kind of list a label of @p label marks.
function kindOfLabel(label: LevelLabel): ListType {
  return label.bullet !== undefined ? "unordered" : "ordered";
}

/// The kind of list @p paragraph is in once @p style's list change applies,
/// null where it is in none.
function kindAfter(paragraph: Element, style: FormatStyle) {
  if (style.list !== undefined) {
    return style.list;
  }
  const label = listLabelOf(paragraph);
  return label === undefined ? null : kindOfLabel(label);
}

/// Whether @p style names only properties the wire carries and the file
/// holds, and an `align` it knows.
function knownStyle(style: FormatStyle) {
  if (style === null || typeof style !== "object") {
    return false;
  }
  let any = false;
  for (const key in style) {
    if (Object.prototype.hasOwnProperty.call(style, key)) {
      if (!offers("data-odr-formats", key)) {
        return false;
      }
      if (key === "color" || key === "highlight") {
        if (
          style[key] !== null &&
          !(
            typeof style[key] === "string" && /^#[0-9a-f]{6}$/i.test(style[key])
          )
        ) {
          return false;
        }
      } else if (key === "size") {
        if (!FIXED_LENGTH.test(style.size!) || !(parseFloat(style.size!) > 0)) {
          return false;
        }
      } else if (toggles.indexOf(key) !== -1) {
        if (typeof style[key as FormatKey] !== "boolean") {
          return false;
        }
      } else if (key === "align") {
        if (alignments.indexOf(style.align!) === -1) {
          return false;
        }
      } else if (key === "indent") {
        if (
          !FIXED_LENGTH.test(style.indent!) ||
          !(pixels(style.indent!, -1) >= 0) ||
          pixels(style.indent!, -1) > MAX_INDENT
        ) {
          return false;
        }
      } else if (key === "list") {
        if ([null, "ordered", "unordered"].indexOf(style.list!) === -1) {
          return false;
        }
      } else if (key === "level") {
        if (!Number.isInteger(style.level) || style.level! < 0) {
          return false;
        }
      } else if (key === "listStart") {
        if (
          style.listStart !== null &&
          !(Number.isInteger(style.listStart) && style.listStart! > 0)
        ) {
          return false;
        }
      } else if (key === "listLabel") {
        if (!knownLabel(style.listLabel)) {
          return false;
        }
      } else if (key === "position") {
        if (["normal", "super", "sub"].indexOf(style.position!) === -1) {
          return false;
        }
      } else if (key === "font") {
        if (typeof style.font !== "string" || style.font === "") {
          return false;
        }
      } else if (properties.indexOf(key as TextKey) === -1) {
        return false;
      }
      any = true;
    }
  }
  return any;
}

// the keys of `format` that a paragraph takes rather than its runs
export const paragraphKeys: FormatKey[] = [
  "align",
  "indent",
  "list",
  "level",
  "listStart",
  "listLabel",
];

/// The run keys of @p style, or null where it has none.
function textKeysOf(style: FormatStyle) {
  let result: TextStyle | null = null;
  for (const key in style) {
    if (
      Object.prototype.hasOwnProperty.call(style, key) &&
      paragraphKeys.indexOf(key as FormatKey) === -1
    ) {
      result = result || {};
      copyKey(result, style, key as TextKey);
    }
  }
  return result;
}

/// The paragraphs @p at reaches, in document order; null where one between
/// its ends cannot be named.
export function paragraphsAt(at: Span): HTMLElement[] | null {
  const first = at.start.paragraph;
  const last = at.end.paragraph;
  if (first === null || last === null) {
    return null;
  }
  if (first === last) {
    return [first];
  }
  const between = paragraphsBetween(first, last);
  return between === null ? null : [first].concat(between, [last]);
}

/// A collapsed range grown to the word the caret sits in, as Word does;
/// null at a word boundary. A range that is not collapsed is itself.
function wordAround(at: Span): Span | null {
  if (at.start.run !== at.end.run || at.start.offset !== at.end.offset) {
    return at;
  }
  const place = at.start;
  if (place.run === null) {
    return null;
  }
  const text = place.run.textContent;
  let from = place.offset;
  let to = place.offset;
  if (
    from <= 0 ||
    to >= text.length ||
    /\s/.test(text[from - 1]) ||
    /\s/.test(text[to])
  ) {
    return null;
  }
  while (from > 0 && !/\s/.test(text[from - 1])) {
    --from;
  }
  while (to < text.length && !/\s/.test(text[to])) {
    ++to;
  }
  return {
    start: { run: place.run, offset: from, paragraph: place.paragraph },
    end: { run: place.run, offset: to, paragraph: place.paragraph },
  };
}

/// States @p style on what @p at covers, cutting a run covered in part so
/// the mark lands on the covered text alone. Answers the range marked, or
/// null where it cannot be named.
export function markRange(at: Span, style: TextStyle): Span | null {
  const start = runFrom(at.start, 1);
  const end = runFrom(at.end, -1);
  if (start === null || end === null) {
    return null;
  }
  if (start.run !== end.run && !coversOnlyText(start, end)) {
    return null;
  }
  if (
    start.paragraph !== end.paragraph &&
    paragraphsBetween(start.paragraph, end.paragraph) === null
  ) {
    return null;
  }

  // an end that covers none of its run steps over to the next one
  const all = runsBetween(start.run, end.run);
  let from = 0;
  let to = all.length - 1;
  if (to < 0) {
    return null;
  }
  let first = start.run;
  let last = end.run;
  let startOffset = start.offset;
  let endOffset = end.offset;
  if (startOffset >= first.textContent.length && from < to) {
    first = all[++from];
    startOffset = 0;
  }
  if (endOffset === 0 && to > from) {
    last = all[--to];
    endOffset = last.textContent.length;
  }
  if (from > to || (first === last && startOffset >= endOffset)) {
    return null;
  }

  if (startOffset > 0) {
    const whole = first.textContent;
    perform(setRunText(first, whole.slice(0, startOffset)));
    const head = first;
    first = perform(insertRun(head, "after", whole.slice(startOffset))).run;
    if (last === head) {
      last = first;
      endOffset -= startOffset;
    }
  }
  if (endOffset < last.textContent.length) {
    const text = last.textContent;
    perform(setRunText(last, text.slice(0, endOffset)));
    perform(insertRun(last, "after", text.slice(endOffset)));
  }

  const runs = runsBetween(first, last);
  for (let i = 0; i < runs.length; ++i) {
    perform(setRunStyle(runs[i], style));
  }
  return {
    start:
      at.start.run === null
        ? at.start
        : { run: first, offset: 0, paragraph: paragraphOf(first)! },
    end:
      at.end.run === null
        ? at.end
        : {
            run: last,
            offset: last.textContent.length,
            paragraph: paragraphOf(last)!,
          },
  };
}

/// @p place, or where it is a paragraph without a run the edge of the next
/// run on the @p direction side; null where neither names text.
function runFrom(place: Place, direction: number): RunPlace | null {
  if (place.run !== null) {
    return place;
  }
  if (runsOf(place.paragraph).length > 0) {
    return null;
  }
  const side =
    direction > 0
      ? Node.DOCUMENT_POSITION_FOLLOWING
      : Node.DOCUMENT_POSITION_PRECEDING;
  const beyond = allRuns().filter(
    (run) => (place.paragraph.compareDocumentPosition(run) & side) !== 0,
  );
  const run = direction > 0 ? beyond[0] : beyond.pop();
  return run === undefined
    ? null
    : {
        run,
        offset: direction > 0 ? 0 : run.textContent.length,
        paragraph: paragraphOf(run)!,
      };
}

/// The runs @p at reaches, for what a toggle or a host's buttons read.
function coveredRuns(at: Span | null) {
  if (at === null || isCollapsed(at)) {
    return at === null || at.start.run === null ? [] : [at.start.run];
  }
  const start = runFrom(at.start, 1);
  const end = runFrom(at.end, -1);
  return start === null || end === null ? [] : runsBetween(start.run, end.run);
}

// Where `state.pending` was set: it is dropped when the caret moves away.
let pendingAt: Place | null = null;

export function dropPending() {
  state.pending = null;
  pendingAt = null;
}

/// Whether @p at is a collapsed caret still where a pending mark was set.
export function pendingApplies(at: Span | null) {
  return (
    state.pending !== null &&
    at !== null &&
    isCollapsed(at) &&
    samePlace(pendingAt, at.start)
  );
}

/// The paragraphs a `format` of @p style's `list` or `level` changes: on a
/// collapsed caret in a list a list type switches the whole list. Null
/// where the core would refuse one of them; only the first needs checking,
/// as each after it follows the one before.
export function listTargets(
  paragraphs: HTMLElement[],
  style: FormatStyle,
  at: Span,
) {
  const first = listOf(paragraphs[0]);
  if (typeof style.list === "string" && isCollapsed(at) && first !== null) {
    return paragraphsOfList(paragraphs[0]);
  }
  if (
    style.list === undefined &&
    !paragraphs.every((each) => listOf(each) !== null)
  ) {
    return null;
  }
  if (style.level !== undefined && style.list !== null) {
    const want = {
      type: style.list || first!.type,
      level: style.level,
    };
    const definition = definitionFor(paragraphs[0], want);
    if (
      definition === null ||
      definition.levels[style.level] === undefined ||
      (style.level > 0 &&
        deepestFor(paragraphs[0], definition.style) < style.level)
    ) {
      return null;
    }
  }
  return paragraphs;
}

/// The list @p paragraph takes from @p style, a `format` of `list` or
/// `level`; undefined where it stays as it is. Without a level a paragraph
/// keeps its own, as deep as the item before it lets it go.
function listFor(
  paragraph: Element,
  style: FormatStyle,
): ParagraphList | null | undefined {
  const current = listOf(paragraph);
  if (style.list === null) {
    return current === null ? undefined : null;
  }
  const type = style.list || current!.type;
  let level = style.level;
  if (level === undefined) {
    level = current === null ? 0 : current.level;
    const definition = definitionFor(paragraph, { type, level });
    level = Math.min(level, deepestFor(paragraph, definition!.style));
  }
  if (current !== null && current.type === type && current.level === level) {
    return undefined;
  }
  return { type, level };
}

/// Puts the selection back on @p at after its paragraphs moved.
function reselect(at: Span) {
  if (at.start.run === null || at.end.run === null) {
    restore(at.start);
    return;
  }
  const range = document.createRange();
  range.setStart(...pointIn(at.start));
  range.setEnd(...pointIn(at.end));
  selectSource(range);
}

/// Moves the listed paragraphs @p paragraphs a level deeper, or higher
/// where @p delta is -1, out of their list from the top level: Tab and
/// Shift+Tab.
export function shiftLevels(
  paragraphs: HTMLElement[],
  delta: number,
  at: Span,
) {
  state.gesture += 1;
  const first = listOf(paragraphs[0]);
  if (
    delta > 0 &&
    deepestFor(paragraphs[0], styleNameOf(topListOf(paragraphs[0]))) <
      first!.level + 1
  ) {
    refuse(null, "range", at);
    return false;
  }
  paragraphs.forEach((paragraph) => {
    const current = listOf(paragraph);
    if (current === null) {
      return;
    }
    const level = current.level + delta;
    let list: ParagraphList | null = null;
    if (level >= 0) {
      // the list keeps its style, whatever kind that marks the level with
      const definition = definitionOf(topListOf(paragraph));
      const shown = definition === null ? undefined : definition.levels[level];
      list = {
        type:
          shown === undefined
            ? current.type
            : isOrdered(shown.format)
              ? "ordered"
              : "unordered",
        level,
      };
      if (current.style !== undefined) {
        list.style = current.style;
      }
    }
    perform(setParagraphList(paragraph, list));
  });
  reselect(at);
  return true;
}

/// States @p style on @p at, for a host's `format` and for a chord. A
/// collapsed caret marks the word it sits in; at a word boundary, or in a
/// paragraph holding no run, the mark waits for the next typed text.
/// Scope `paragraph` holds the range, not the style: a mark inside one
/// paragraph opens none.
export function format(style: FormatStyle, at: Span | null) {
  state.gesture += 1;
  if (!odr.editing.isEnabled()) {
    refuse(null, "readOnly", at);
    return false;
  }
  if (!knownStyle(style)) {
    refuse(null, "unsupportedEdit", at);
    return false;
  }
  if (at === null) {
    refuse(null, "range", at);
    return false;
  }
  if (outOfScope(at)) {
    refuse(null, "outOfScope", at);
    return false;
  }
  // every paragraph has to be nameable before any run is marked, or a
  // refusal would leave half a gesture on the page
  let paragraphs: HTMLElement[] | null = [];
  const listed = style.list !== undefined || style.level !== undefined;
  const restarting = style.listStart !== undefined;
  const relabelling = style.listLabel !== undefined;
  const indents = style.indent !== undefined;
  if (
    style.align !== undefined ||
    indents ||
    listed ||
    restarting ||
    relabelling
  ) {
    paragraphs = paragraphsAt(at);
    // a list's level indents its items
    if (
      paragraphs === null ||
      (indents && (listed || paragraphs.some(listOf)))
    ) {
      refuse(null, "range", at);
      return false;
    }
  }
  const targets = listed ? listTargets(paragraphs, style, at) : [];
  // a restart along with a list change is checked where the change itself
  // decides it: a bulleted or nested target, or none
  if (
    targets === null ||
    (restarting &&
      !listed &&
      setListStart(paragraphs[0], style.listStart!) === null) ||
    (restarting &&
      listed &&
      (style.list === null ||
        style.list === "unordered" ||
        (style.level !== undefined && style.level !== 0))) ||
    (relabelling &&
      !listed &&
      !paragraphs.every(
        (paragraph) => setListLabel(paragraph, style.listLabel!) !== null,
      )) ||
    (relabelling &&
      listed &&
      !paragraphs.every(
        (paragraph) =>
          kindAfter(paragraph, style) === kindOfLabel(style.listLabel!),
      ))
  ) {
    refuse(null, "range", at);
    return false;
  }
  const align = function () {
    const own: ParagraphStyle = {};
    if (style.align !== undefined) {
      own.align = style.align!;
    }
    if (indents) {
      own.indent = style.indent;
    }
    if (Object.keys(own).length > 0) {
      paragraphs.forEach((paragraph) => {
        perform(setParagraphStyle(paragraph, own));
      });
    }
    targets.forEach((target) => {
      const list = listFor(target, style);
      if (list !== undefined) {
        if (list === null) {
          perform(setParagraphList(target, null));
        } else {
          enterList(target, list);
        }
      }
    });
    // where it restarts follows from the list the paragraph is now in
    if (restarting) {
      perform(setListStart(paragraphs[0], style.listStart!));
    }
    // one step per level of a list style, which every list of it shows
    for (let j = 0; j < paragraphs.length && relabelling; ++j) {
      const shown = listLabelOf(paragraphs[j]);
      if (JSON.stringify(shown) !== JSON.stringify(style.listLabel)) {
        perform(setListLabel(paragraphs[j], style.listLabel!));
      }
    }
  };

  const text = textKeysOf(style);
  let caretInWord: number | null = null;
  if (text === null) {
    align();
    if (listed || restarting || relabelling) {
      reselect(at);
    }
    reportSelection(true);
    return true;
  }
  if (isCollapsed(at)) {
    const word = wordAround(at);
    if (word === null) {
      align();
      if (listed || restarting || relabelling) {
        reselect(at);
      }
      state.pending = pendingApplies(at) ? merged(state.pending!, text) : text;
      pendingAt = at.start;
      reportSelection(true);
      return true;
    }
    caretInWord = at.start.offset - word.start.offset;
    at = word;
  }
  const marked = markRange(at, text);
  if (marked === null) {
    refuse(null, "range", at);
    return false;
  }
  align();
  if (caretInWord === null) {
    selectRange(marked);
  } else {
    placeCaret(marked.start.run!, caretInWord);
    reportSelection(true);
  }
  return true;
}

/// The style a toggle reads at @p at: the caret's word or the selection,
/// with a pending mark over it.
function shownAt(at: Span | null): SelectionStyle {
  if (at === null) {
    return {};
  }
  const covering = isCollapsed(at) ? wordAround(at) || at : at;
  const summary: SelectionStyle = summaryOf(coveredRuns(covering));
  const paragraphs = paragraphsAt(at);
  if (paragraphs !== null) {
    let align = alignOf(paragraphs[0]);
    for (let i = 1; i < paragraphs.length && align !== null; ++i) {
      if (alignOf(paragraphs[i]) !== align) {
        align = null;
      }
    }
    if (align !== null) {
      summary.align = align;
    }
    const lists = paragraphs.map(listOf);
    const indents = paragraphs.map(indentOf).map(centimetres);
    if (
      !lists.some(Boolean) &&
      indents.every((indent) => indent === indents[0])
    ) {
      summary.indent = indents[0];
    }
    const same = function (key: "type" | "level") {
      return lists.every(
        (list) => (list && list[key]) === (lists[0] && lists[0][key]),
      );
    };
    if (same("type")) {
      summary.list = lists[0] === null ? null : lists[0].type;
      if (lists[0] !== null && same("level")) {
        summary.level = lists[0].level;
      }
    }
    if (
      lists[0] !== null &&
      lists[0].type === "ordered" &&
      lists[0].level === 0
    ) {
      summary.listStart = listStartOf(paragraphs[0]);
    }
    const labels = paragraphs.map((paragraph) =>
      JSON.stringify(listLabelOf(paragraph)),
    );
    if (lists[0] !== null && labels.every((label) => label === labels[0])) {
      summary.listLabel = listLabelOf(paragraphs[0]);
    }
  }
  return pendingApplies(at) ? merged(summary, state.pending!) : summary;
}

// half an inch, as Word's buttons
const INDENT_STEP = 48;
// 22in, the most Word takes
const MAX_INDENT = 2112;

/// Moves the paragraphs the selection reaches a step in, or out where
/// @p out: a list by a level, any other by `INDENT_STEP`.
export function shiftIndent(out?: boolean) {
  finishComposition();
  return withView(() => {
    recordWritten();
    const at = rangeOf({});
    if (!odr.editing.isEnabled()) {
      refuse(null, "readOnly", at);
      return false;
    }
    const paragraphs = at === null ? null : paragraphsAt(at);
    if (paragraphs === null) {
      refuse(null, "range", at);
      return false;
    }
    if (outOfScope(at!)) {
      refuse(null, "outOfScope", at);
      return false;
    }
    const listed = listOf(paragraphs[0]) !== null;
    if (!offers("data-odr-formats", listed ? "level" : "indent")) {
      refuse(null, "unsupportedEdit", at);
      return false;
    }
    if (listed) {
      const shifted = shiftLevels(paragraphs, out ? -1 : 1, at!);
      reportSelection(shifted);
      return shifted;
    }
    state.gesture += 1;
    paragraphs.forEach((paragraph) => {
      const indent = indentOf(paragraph);
      const next = out
        ? Math.max(indent - INDENT_STEP, 0)
        : Math.min(indent + INDENT_STEP, MAX_INDENT);
      // one past the bound already stays
      const moves = out ? next < indent : next > indent;
      if (moves && listOf(paragraph) === null) {
        perform(setParagraphStyle(paragraph, { indent: centimetres(next) }));
      }
    });
    reportSelection(true);
    return true;
  });
}

/// Flips @p property at @p at; a mixed selection turns on, as Word does.
export function toggle(property: ToggleProperty, at: Span | null) {
  const style: FormatStyle = {};
  if (listTypes[property] !== undefined) {
    const type = listTypes[property];
    style.list = shownAt(at).list === type ? null : type;
  } else if (positions[property] !== undefined) {
    const raised = shownAt(at).position === positions[property];
    style.position = raised ? "normal" : positions[property];
  } else if (toggles.indexOf(property) !== -1) {
    style[property as TextToggle] =
      shownAt(at)[property as TextToggle] !== true;
  } else {
    refuse(null, "unsupportedEdit", at);
    return false;
  }
  return format(style, at);
}

/// Marks @p typed, which `replaceRange` just put before @p caret, with the
/// pending mark, and answers where the caret then sits.
export function applyPending(caret: Place, typed: string): Place {
  const mark = state.pending!;
  dropPending();
  const marked = markRange(
    {
      start: {
        run: caret.run,
        offset: caret.offset - typed.length,
        paragraph: caret.paragraph,
      },
      end: caret,
    },
    mark,
  );
  if (marked === null) {
    return caret;
  }
  return {
    run: marked.end.run!,
    offset: marked.end.run!.textContent.length,
    paragraph: marked.end.paragraph,
  };
}

// what the selection last reported, so a move that changes nothing is quiet
let lastReported: string | null = null;

/// Reports what the selection shows; @p force says so even where it did
/// not change, as when a pending mark was set over it.
export function reportSelection(force: boolean) {
  if (!odr.editing.isEnabled()) {
    return;
  }
  const at = rangeOf({});
  if (state.pending !== null && !pendingApplies(at)) {
    dropPending();
  }
  const summary = shownAt(at);
  const key = JSON.stringify(summary);
  if (key === lastReported && force !== true) {
    return;
  }
  lastReported = key;
  odr.editing.selectionChanged(summary);
}

function onSelectionChange() {
  reportSelection(false);
  markActiveFrame();
  markSelectedFrame();
}

// ------------------------------------------------------------ frame boxes

/// Whether @p frame takes a place as well as a size: one the page places
/// itself, as on a slide, not one in the flow of the text, nor one an odf
/// transform places, which turns it about its corner.
function isPlaced(frame: HTMLElement) {
  return (
    frame.style.position === "absolute" &&
    !/^0(px)? 0(px)?/.test(frame.style.transformOrigin)
  );
}

/// The element of the model @p element shows; null for none, as in the
/// header of a page.
export function modelOf(element: HTMLElement): HTMLElement | null {
  const view = viewAdapter();
  if (!view) {
    return element;
  }
  const shown = element.closest("[data-odr-source-id]");
  const record = shown === null ? undefined : view.mapping(shown);
  return record === undefined ? null : (record.source as HTMLElement);
}

/// Draws handles on the frame the selection holds whole, and takes them
/// off any other.
export function markSelectedFrame() {
  const whole = odr.editing.isEnabled() ? selectedWhole() : null;
  const frame =
    whole !== null && whole.tagName !== "BR" && whole.tagName !== "TABLE"
      ? shownOf(whole)
      : null;
  if (state.handles !== null && state.handles.parentNode === frame) {
    return;
  }
  if (state.handles !== null) {
    state.handles.parentNode!.removeChild(state.handles);
    state.handles = null;
  }
  if (frame === null) {
    return;
  }
  state.handles = document.createElement("div");
  state.handles.className = "odr-frame-handles";
  state.handles.setAttribute("contenteditable", "false");
  const kinds = isPlaced(frame)
    ? ["move", "nw", "n", "ne", "e", "se", "s", "sw", "w"]
    : ["se"];
  kinds.forEach((kind) => {
    const handle = document.createElement("div");
    handle.className = "odr-frame-handle";
    handle.setAttribute("data-odr-handle", kind);
    state.handles!.appendChild(handle);
  });
  frame.appendChild(state.handles);
}

// A handle resizes the frame from its edge, the move layer of a placed
// frame moves it; the frame follows the pointer and the box is one edit,
// on release. A press on the move layer that does not move puts the caret
// where it was.
function onHandleDown(event: PointerEvent) {
  const kind =
    state.handles !== null && event.button === 0
      ? (event.target as Element).getAttribute("data-odr-handle")
      : null;
  if (kind === null || !state.handles!.contains(event.target as Element)) {
    return;
  }
  event.preventDefault();
  const frame = state.handles!.parentNode as HTMLElement;
  // the box as the renderer wrote it, which layout rounds to pixels
  const start = {
    x: event.clientX,
    y: event.clientY,
    left: pixels(frame.style.left, frame.offsetLeft),
    top: pixels(frame.style.top, frame.offsetTop),
    width: pixels(frame.style.width, frame.offsetWidth),
    height: pixels(frame.style.height, frame.offsetHeight),
  };
  const zoom = frame.getBoundingClientRect().width / start.width || 1;
  const before = {} as Box;
  (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
    before[key] = frame.style[boxProperties[key]];
  });
  let box: Partial<Box> | null = null;
  const target = event.target as HTMLElement;
  try {
    target.setPointerCapture(event.pointerId);
  } catch (error) {
    // a pointer the browser did not report, as a script dispatches one
  }

  const follow = function (moved: PointerEvent) {
    const dx = (moved.clientX - start.x) / zoom;
    const dy = (moved.clientY - start.y) / zoom;
    let left = start.left;
    let top = start.top;
    let width = start.width;
    let height = start.height;
    if (kind === "move") {
      left += dx;
      top += dy;
    } else {
      // a frame keeps at least a handle's breadth
      if (/e/.test(kind)) {
        width = Math.max(8, start.width + dx);
      }
      if (/w/.test(kind)) {
        width = Math.max(8, start.width - dx);
        left = start.left + start.width - width;
      }
      if (/s/.test(kind)) {
        height = Math.max(8, start.height + dy);
      }
      if (/n/.test(kind)) {
        height = Math.max(8, start.height - dy);
        top = start.top + start.height - height;
      }
    }
    box = {};
    if (left !== start.left || top !== start.top) {
      box.x = centimetres(left);
      box.y = centimetres(top);
    }
    if (width !== start.width || height !== start.height) {
      box.width = centimetres(width);
      box.height = centimetres(height);
    }
    (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
      frame.style[boxProperties[key]] =
        box![key] === undefined ? before[key] : box![key];
    });
  };
  const release = function (ended: PointerEvent) {
    target.removeEventListener("pointermove", follow);
    target.removeEventListener("pointerup", release);
    target.removeEventListener("pointercancel", release);
    (Object.keys(boxProperties) as BoxKey[]).forEach((key) => {
      frame.style[boxProperties[key]] = before[key];
    });
    const moved = box !== null && Object.keys(box).length > 0;
    if (ended.type === "pointerup" && moved) {
      state.gesture += 1;
      if (odr.editing.scope() === "paragraph") {
        refuse(null, "outOfScope", null);
        return;
      }
      withView(() => {
        perform(setFrameBox(modelOf(frame)!, box!));
      });
      return;
    }
    if (ended.type === "pointerup" && kind === "move") {
      state.handles!.parentNode!.removeChild(state.handles!);
      state.handles = null;
      const at = document.caretRangeFromPoint
        ? document.caretRangeFromPoint(ended.clientX, ended.clientY)
        : null;
      if (at !== null) {
        window.getSelection()!.removeAllRanges();
        window.getSelection()!.addRange(at);
      }
    }
  };
  target.addEventListener("pointermove", follow);
  target.addEventListener("pointerup", release);
  target.addEventListener("pointercancel", release);
}

// Escape in a text box on a slide selects the box, so Delete takes it
function onEscape(event: KeyboardEvent) {
  if (
    event.key !== "Escape" ||
    !odr.editing.isEnabled() ||
    !odr.takesKeys("shortcuts")
  ) {
    return;
  }
  const frame = selectedIn("[data-odr-page] .odr-text-frame[data-odr-id]");
  if (frame !== null) {
    event.preventDefault();
    selectWhole(frame);
  }
}

// a press on a picture selects it whole, which a browser does not do
function onFrameDown(event: MouseEvent) {
  if (!odr.editing.isEnabled() || event.button !== 0) {
    return;
  }
  const pressed = modelOf(event.target as HTMLElement);
  const picture = pressed === null ? null : pictureOf(pressed, root);
  // a comment, a table and a shape have text of their own, where a press
  // puts the caret; a shape is selected beside it
  if (
    picture !== null &&
    !/^(X-ANNOTATION|TABLE)$/.test(picture.tagName) &&
    !picture.contains(pressed!.closest("x-p"))
  ) {
    event.preventDefault();
    selectWhole(picture);
  }
}

/// Puts the caret into the cell after @p cell, or before it with @p back;
/// past the last cell a row is added, as Word does.
function moveToCell(cell: HTMLTableCellElement, back: boolean) {
  const table = cell.closest("table")!;
  const cells: HTMLTableCellElement[] = [];
  for (let r = 0; r < table.rows.length; ++r) {
    cells.push(...table.rows[r].cells);
  }
  const by = back ? -1 : 1;
  let at = cells.indexOf(cell) + by;
  // a cell may hold no paragraph a caret goes into
  while (cells[at] !== undefined && cells[at].querySelector("x-p") === null) {
    at += by;
  }
  const next = cells[at];
  if (next === undefined) {
    if (!back) {
      tableGesture(true, true, { after: true });
    }
    return;
  }
  finishComposition();
  withView(() => {
    restore({
      paragraph: next.querySelector<HTMLElement>("x-p")!,
      run: null,
      offset: 0,
    });
    return true;
  });
}

// Tab and Shift+Tab move list items a level, and else from cell to cell;
// outside both Tab types a tab, as it does in Word
function onTab(event: KeyboardEvent) {
  if (
    event.key !== "Tab" ||
    event.ctrlKey ||
    event.metaKey ||
    event.altKey ||
    !odr.editing.isEnabled() ||
    !odr.takesKeys("shortcuts")
  ) {
    return;
  }
  const at = rangeOf({});
  const paragraphs = at === null ? null : paragraphsAt(at);
  // a control the host put on the page keeps its Tab
  const target = event.target;
  if (
    paragraphs === null ||
    (target instanceof Element &&
      target !== document.body &&
      !(target as HTMLElement).isContentEditable)
  ) {
    return;
  }
  const list = listOf(paragraphs[0]);
  const cell = paragraphs[0].closest("td");
  event.preventDefault();
  if (list === null && cell !== null) {
    moveToCell(cell, event.shiftKey);
    return;
  }
  if (list === null && event.shiftKey) {
    return;
  }
  if (outOfScope(at!)) {
    refuse(null, "outOfScope", at);
    return;
  }
  finishComposition();
  withView(() => {
    recordWritten();
    if (list !== null) {
      return shiftLevels(paragraphs, event.shiftKey ? -1 : 1, at!);
    }
    state.gesture += 1;
    const caret = typeOver(at!, "\t", at!);
    if (caret === null) {
      refuse(null, "range", at);
      return;
    }
    restore(caret);
  });
}

// ----------------------------------------------------------------- frames

// On a slide or a drawing page the frame the caret is in, and every empty
// one, are marked for `document.css`. A text document's frames are left
// alone: its pages may be a projection that watches the source's attributes.

let activeFrame: Element | null = null;
let activePage: HTMLElement | null = null;

export function markActiveFrame() {
  const page = odr.editing.isEnabled() ? selectedPage() : null;
  // a slide or a text box just inserted is entered before it was marked
  if (page !== activePage) {
    markFrames(page);
    activePage = page;
  }
  const node = page === null ? null : window.getSelection()!.anchorNode;
  const element =
    node && (node.nodeType === 1 ? (node as Element) : node.parentElement);
  const frame = element ? element.closest(".odr-text-frame") : null;
  if (frame === activeFrame) {
    return;
  }
  if (activeFrame !== null) {
    activeFrame.classList.remove("odr-text-frame-active");
  }
  if (frame !== null) {
    frame.classList.add("odr-text-frame-active");
  }
  activeFrame = frame;
}

// a lazy slide fills after the mode was turned on
function onChunkFilled(event: Event) {
  if (odr.editing.isEnabled()) {
    markFrames(event.target as HTMLElement);
  }
}

/// Marks the empty frames of @p page, or of every page where it is
/// undefined; a null page is none.
export function markFrames(page?: HTMLElement | null) {
  const scopes = page === undefined ? pages() : page === null ? [] : [page];
  scopes.forEach((scope) => {
    scope.querySelectorAll(".odr-text-frame").forEach((frame) => {
      const empty = Array.from(frame.querySelectorAll("x-p")).every(
        (paragraph) => paragraph.textContent === "",
      );
      frame.classList.toggle("odr-text-frame-empty", empty);
    });
  });
}

export function listenToFormat() {
  document.addEventListener("selectionchange", onSelectionChange);
  root.addEventListener("pointerdown", onHandleDown);
  document.addEventListener("keydown", onEscape);
  root.addEventListener("mousedown", onFrameDown);
  document.addEventListener("keydown", onTab);
  document.addEventListener("odr-chunk-filled", onChunkFilled);
}
