// The style of what is selected: reading it and changing it.

import type {
  Alignment,
  FormatKey,
  FormatStyle,
  ListType,
  SelectionStyle,
  ToggleProperty,
} from "../../page-api";
import { isCollapsed, paragraphsAt } from "./caret.ts";
import type { Span } from "./caret.ts";
import { merged } from "./coalesce.ts";
import { listLabelOf, listOf, listStartOf } from "./lists.ts";
import type { LevelLabel } from "./lists.ts";
import { wordAround } from "./marks.ts";
import { cellAt } from "./table-gestures.ts";
import { indentOf } from "./model.ts";
import { alignments, alignOf, copyKey, setParagraphStyle } from "./styles.ts";
import type { ParagraphStyle, TextKey, TextStyle } from "./styles.ts";
import { centimetres, FIXED_LENGTH, isCount, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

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
      ? numberFormats.includes(label.format!)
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
  for (const key of Object.keys(style)) {
    if (!paragraphKeys.includes(key as FormatKey)) {
      result ??= {};
      copyKey(result, style, key as TextKey);
    }
  }
  return result;
}

// half an inch, as Word's buttons
const INDENT_STEP = 48;

// 22in, the most Word takes
const MAX_INDENT = 2112;

const isColor = (value: string | null) =>
  value === null ||
  (typeof value === "string" && /^#[0-9a-f]{6}$/i.test(value));

const isFlag = (value: boolean) => typeof value === "boolean";

/// Which values `format` takes, by key.
const takes: {
  [Key in Exclude<FormatKey, "fill">]: (
    value: Required<FormatStyle>[Key],
  ) => boolean;
} = {
  bold: isFlag,
  italic: isFlag,
  underline: isFlag,
  strikethrough: isFlag,
  highlight: isColor,
  color: isColor,
  size: (size) => FIXED_LENGTH.test(size) && parseFloat(size) > 0,
  font: (font) => typeof font === "string" && font !== "",
  position: (position) => ["normal", "super", "sub"].includes(position),
  align: (align) => alignments.includes(align!),
  indent: (indent) =>
    FIXED_LENGTH.test(indent) &&
    pixels(indent, -1) >= 0 &&
    pixels(indent, -1) <= MAX_INDENT,
  list: (list) => [null, "ordered", "unordered"].includes(list),
  level: (level) => isCount(level, 0, Infinity),
  listStart: (start) => start === null || isCount(start, 1, Infinity),
  listLabel: knownLabel,
};

/// The value all of @p values are, undefined where they differ.
function shared<T>(values: T[]): T | undefined {
  return values.every((value) => value === values[0]) ? values[0] : undefined;
}

export class Format extends Part<DocumentEditor> {
  private get model() {
    return this.owner.model;
  }

  // what the selection last reported, so a move that changes nothing is quiet
  private lastReported: string | null = null;

  /// Whether @p style names only properties the wire carries and the file
  /// holds, and an `align` it knows.
  private knownStyle(style: FormatStyle) {
    if (style === null || typeof style !== "object") {
      return false;
    }
    const keys = Object.keys(style) as FormatKey[];
    return (
      keys.length > 0 &&
      keys.every(
        (key) =>
          this.model.offers("data-odr-formats", key) &&
          Object.prototype.hasOwnProperty.call(takes, key) &&
          (takes[key as keyof typeof takes] as (value: unknown) => boolean)(
            style[key],
          ),
      )
    );
  }

  /// States @p style on @p at, for a host's `format` and for a chord. A
  /// collapsed caret marks the word it sits in; at a word boundary, or in a
  /// paragraph holding no run, the mark waits for the next typed text.
  /// Scope `paragraph` holds the range, not the style: a mark inside one
  /// paragraph opens none.
  format(style: FormatStyle, at: Span | null) {
    this.owner.history.beginGesture();
    if (!this.api.editing.isEnabled()) {
      this.model.refuse("readOnly", at);
      return false;
    }
    if (!this.knownStyle(style)) {
      this.model.refuse("unsupportedEdit", at);
      return false;
    }
    if (at === null) {
      this.model.refuse("range", at);
      return false;
    }
    if (this.model.outOfScope(at)) {
      this.model.refuse("outOfScope", at);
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
        this.model.refuse("range", at);
        return false;
      }
    }
    const targets = listed
      ? this.owner.listGestures.listTargets(paragraphs, style, at)
      : [];
    // a restart along with a list change is checked where the change itself
    // decides it: a bulleted or nested target, or none
    if (
      targets === null ||
      (restarting &&
        !listed &&
        this.owner.listChanges.setListStart(paragraphs[0], style.listStart!) ===
          null) ||
      (restarting &&
        listed &&
        (style.list === null ||
          style.list === "unordered" ||
          (style.level !== undefined && style.level !== 0))) ||
      (relabelling &&
        !listed &&
        !paragraphs.every(
          (paragraph) =>
            this.owner.listChanges.setListLabel(paragraph, style.listLabel!) !==
            null,
        )) ||
      (relabelling &&
        listed &&
        !paragraphs.every(
          (paragraph) =>
            kindAfter(paragraph, style) === kindOfLabel(style.listLabel!),
        ))
    ) {
      this.model.refuse("range", at);
      return false;
    }
    const applyParagraphKeys = () => {
      const own: ParagraphStyle = {};
      if (style.align !== undefined) {
        own.align = style.align!;
      }
      if (indents) {
        own.indent = style.indent;
      }
      if (Object.keys(own).length > 0) {
        paragraphs.forEach((paragraph) => {
          this.owner.history.perform(setParagraphStyle(paragraph, own));
        });
      }
      targets.forEach((target) => {
        const list = this.owner.listGestures.listFor(target, style);
        if (list !== undefined) {
          if (list === null) {
            this.owner.history.perform(
              this.owner.listChanges.setParagraphList(target, null),
            );
          } else {
            this.owner.listGestures.enterList(target, list);
          }
        }
      });
      // where it restarts follows from the list the paragraph is now in
      if (restarting) {
        this.owner.history.perform(
          this.owner.listChanges.setListStart(paragraphs[0], style.listStart!),
        );
      }
      // one step per level of a list style, which every list of it shows
      for (let j = 0; j < paragraphs.length && relabelling; ++j) {
        const shown = listLabelOf(paragraphs[j]);
        if (JSON.stringify(shown) !== JSON.stringify(style.listLabel)) {
          this.owner.history.perform(
            this.owner.listChanges.setListLabel(
              paragraphs[j],
              style.listLabel!,
            ),
          );
        }
      }
    };

    const text = textKeysOf(style);
    const covered = wordAround(at);
    if (text === null || covered === null) {
      applyParagraphKeys();
      if (listed || restarting || relabelling) {
        this.owner.listGestures.reselect(at);
      }
      if (text !== null) {
        this.owner.marks.setPending(
          this.owner.marks.pendingApplies(at)
            ? merged(this.owner.marks.pending!, text)
            : text,
          at.start,
        );
      }
      this.reportSelection(true);
      return true;
    }
    const marked = this.owner.marks.markRange(covered, text);
    if (marked === null) {
      this.model.refuse("range", covered);
      return false;
    }
    applyParagraphKeys();
    if (isCollapsed(at)) {
      this.owner.caret.placeCaret(
        marked.start.run!,
        at.start.offset - covered.start.offset,
      );
      this.reportSelection(true);
    } else {
      this.owner.caret.selectRange(marked);
    }
    return true;
  }

  /// The style a toggle reads at @p at: the caret's word or the selection,
  /// with a pending mark over it.
  private shownAt(at: Span | null): SelectionStyle {
    if (at === null) {
      return {};
    }
    const covering = wordAround(at) ?? at;
    const summary: SelectionStyle = this.owner.marks.summaryOf(
      this.owner.marks.coveredRuns(covering),
    );
    if (cellAt(at) !== null) {
      summary.table = true;
    }
    const paragraphs = paragraphsAt(at);
    if (paragraphs !== null) {
      const align = shared(paragraphs.map(alignOf));
      if (align) {
        summary.align = align;
      }
      const lists = paragraphs.map(listOf);
      const indent = shared(paragraphs.map(indentOf).map(centimetres));
      if (!lists.some(Boolean) && indent !== undefined) {
        summary.indent = indent;
      }
      const type = shared(lists.map((list) => list?.type ?? null));
      if (type !== undefined) {
        summary.list = type;
      }
      const level = shared(lists.map((list) => list?.level));
      if (type && level !== undefined) {
        summary.level = level;
      }
      if (lists[0]?.type === "ordered" && lists[0].level === 0) {
        summary.listStart = listStartOf(paragraphs[0]);
      }
      const label = shared(
        paragraphs.map((paragraph) => JSON.stringify(listLabelOf(paragraph))),
      );
      if (label !== undefined) {
        summary.listLabel = listLabelOf(paragraphs[0]);
      }
    }
    return this.owner.marks.pendingApplies(at)
      ? merged(summary, this.owner.marks.pending!)
      : summary;
  }

  /// Moves the paragraphs the selection reaches a step in, or out where
  /// @p out: a list by a level, any other by `INDENT_STEP`.
  readonly shiftIndent = (out?: boolean) =>
    this.owner.composition.apart(() => {
      const at = this.owner.caret.spanOf({});
      if (!this.api.editing.isEnabled()) {
        this.model.refuse("readOnly", at);
        return false;
      }
      const paragraphs = at === null ? null : paragraphsAt(at);
      if (paragraphs === null) {
        this.model.refuse("range", at);
        return false;
      }
      if (this.model.outOfScope(at!)) {
        this.model.refuse("outOfScope", at);
        return false;
      }
      const listed = listOf(paragraphs[0]) !== null;
      if (!this.model.offers("data-odr-formats", listed ? "level" : "indent")) {
        this.model.refuse("unsupportedEdit", at);
        return false;
      }
      if (listed) {
        const shifted = this.owner.listGestures.shiftLevels(
          paragraphs,
          out ? -1 : 1,
          at!,
        );
        this.reportSelection(shifted);
        return shifted;
      }
      this.owner.history.beginGesture();
      paragraphs.forEach((paragraph) => {
        const indent = indentOf(paragraph);
        const next = out
          ? Math.max(indent - INDENT_STEP, 0)
          : Math.min(indent + INDENT_STEP, MAX_INDENT);
        // one past the bound already stays
        const moves = out ? next < indent : next > indent;
        if (moves && listOf(paragraph) === null) {
          this.owner.history.perform(
            setParagraphStyle(paragraph, { indent: centimetres(next) }),
          );
        }
      });
      this.reportSelection(true);
      return true;
    });

  /// Flips @p property at @p at; a mixed selection turns on, as Word does.
  toggle(property: ToggleProperty, at: Span | null) {
    const style: FormatStyle = {};
    if (listTypes[property] !== undefined) {
      const type = listTypes[property];
      style.list = this.shownAt(at).list === type ? null : type;
    } else if (positions[property] !== undefined) {
      const raised = this.shownAt(at).position === positions[property];
      style.position = raised ? "normal" : positions[property];
    } else if (toggles.includes(property)) {
      style[property as TextToggle] =
        this.shownAt(at)[property as TextToggle] !== true;
    } else {
      this.model.refuse("unsupportedEdit", at);
      return false;
    }
    return this.format(style, at);
  }

  /// Reports what the selection shows; @p force says so even where it did
  /// not change, as when a pending mark was set over it.
  reportSelection(force: boolean) {
    if (!this.api.editing.isEnabled()) {
      return;
    }
    const at = this.owner.caret.spanOf({});
    if (
      this.owner.marks.pending !== null &&
      !this.owner.marks.pendingApplies(at)
    ) {
      this.owner.marks.dropPending();
    }
    this.owner.caret.keep(at);
    const summary = this.shownAt(at);
    const key = JSON.stringify(summary);
    if (key === this.lastReported && !force) {
      return;
    }
    this.lastReported = key;
    this.parts.editing.selectionChanged(summary);
  }
}
