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
import { indentOf } from "./model.ts";
import { alignments, alignOf, copyKey, setParagraphStyle } from "./styles.ts";
import type { ParagraphStyle, TextKey, TextStyle } from "./styles.ts";
import { centimetres, FIXED_LENGTH, pixels } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { TextEditor } from "./text-editor.ts";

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

// half an inch, as Word's buttons
const INDENT_STEP = 48;

// 22in, the most Word takes
const MAX_INDENT = 2112;

export class Format extends Part<TextEditor> {
  // what the selection last reported, so a move that changes nothing is quiet
  private lastReported: string | null = null;

  /// Whether @p style names only properties the wire carries and the file
  /// holds, and an `align` it knows.
  private knownStyle(style: FormatStyle) {
    if (style === null || typeof style !== "object") {
      return false;
    }
    let any = false;
    for (const key in style) {
      if (Object.prototype.hasOwnProperty.call(style, key)) {
        if (!this.owner.model.offers("data-odr-formats", key)) {
          return false;
        }
        if (key === "color" || key === "highlight") {
          if (
            style[key] !== null &&
            !(
              typeof style[key] === "string" &&
              /^#[0-9a-f]{6}$/i.test(style[key])
            )
          ) {
            return false;
          }
        } else if (key === "size") {
          if (
            !FIXED_LENGTH.test(style.size!) ||
            !(parseFloat(style.size!) > 0)
          ) {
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

  /// States @p style on @p at, for a host's `format` and for a chord. A
  /// collapsed caret marks the word it sits in; at a word boundary, or in a
  /// paragraph holding no run, the mark waits for the next typed text.
  /// Scope `paragraph` holds the range, not the style: a mark inside one
  /// paragraph opens none.
  format(style: FormatStyle, at: Span | null) {
    this.owner.state.gesture += 1;
    if (!this.api.editing.isEnabled()) {
      this.owner.model.refuse(null, "readOnly", at);
      return false;
    }
    if (!this.knownStyle(style)) {
      this.owner.model.refuse(null, "unsupportedEdit", at);
      return false;
    }
    if (at === null) {
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    if (this.owner.model.outOfScope(at)) {
      this.owner.model.refuse(null, "outOfScope", at);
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
        this.owner.model.refuse(null, "range", at);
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
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    const align = () => {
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
    let caretInWord: number | null = null;
    if (text === null) {
      align();
      if (listed || restarting || relabelling) {
        this.owner.listGestures.reselect(at);
      }
      this.reportSelection(true);
      return true;
    }
    if (isCollapsed(at)) {
      const word = wordAround(at);
      if (word === null) {
        align();
        if (listed || restarting || relabelling) {
          this.owner.listGestures.reselect(at);
        }
        this.owner.marks.setPending(
          this.owner.marks.pendingApplies(at)
            ? merged(this.owner.state.pending!, text)
            : text,
          at.start,
        );
        this.reportSelection(true);
        return true;
      }
      caretInWord = at.start.offset - word.start.offset;
      at = word;
    }
    const marked = this.owner.marks.markRange(at, text);
    if (marked === null) {
      this.owner.model.refuse(null, "range", at);
      return false;
    }
    align();
    if (caretInWord === null) {
      this.owner.caret.selectRange(marked);
    } else {
      this.owner.caret.placeCaret(marked.start.run!, caretInWord);
      this.reportSelection(true);
    }
    return true;
  }

  /// The style a toggle reads at @p at: the caret's word or the selection,
  /// with a pending mark over it.
  private shownAt(at: Span | null): SelectionStyle {
    if (at === null) {
      return {};
    }
    const covering = isCollapsed(at) ? wordAround(at) || at : at;
    const summary: SelectionStyle = this.owner.marks.summaryOf(
      this.owner.marks.coveredRuns(covering),
    );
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
    return this.owner.marks.pendingApplies(at)
      ? merged(summary, this.owner.state.pending!)
      : summary;
  }

  /// Moves the paragraphs the selection reaches a step in, or out where
  /// @p out: a list by a level, any other by `INDENT_STEP`.
  readonly shiftIndent = (out?: boolean) => {
    this.owner.composition.finishComposition();
    return this.owner.model.withView(() => {
      this.owner.composition.recordWritten();
      const at = this.owner.caret.rangeOf({});
      if (!this.api.editing.isEnabled()) {
        this.owner.model.refuse(null, "readOnly", at);
        return false;
      }
      const paragraphs = at === null ? null : paragraphsAt(at);
      if (paragraphs === null) {
        this.owner.model.refuse(null, "range", at);
        return false;
      }
      if (this.owner.model.outOfScope(at!)) {
        this.owner.model.refuse(null, "outOfScope", at);
        return false;
      }
      const listed = listOf(paragraphs[0]) !== null;
      if (
        !this.owner.model.offers(
          "data-odr-formats",
          listed ? "level" : "indent",
        )
      ) {
        this.owner.model.refuse(null, "unsupportedEdit", at);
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
      this.owner.state.gesture += 1;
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
  };

  /// Flips @p property at @p at; a mixed selection turns on, as Word does.
  toggle(property: ToggleProperty, at: Span | null) {
    const style: FormatStyle = {};
    if (listTypes[property] !== undefined) {
      const type = listTypes[property];
      style.list = this.shownAt(at).list === type ? null : type;
    } else if (positions[property] !== undefined) {
      const raised = this.shownAt(at).position === positions[property];
      style.position = raised ? "normal" : positions[property];
    } else if (toggles.indexOf(property) !== -1) {
      style[property as TextToggle] =
        this.shownAt(at)[property as TextToggle] !== true;
    } else {
      this.owner.model.refuse(null, "unsupportedEdit", at);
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
    const at = this.owner.caret.rangeOf({});
    if (
      this.owner.state.pending !== null &&
      !this.owner.marks.pendingApplies(at)
    ) {
      this.owner.marks.dropPending();
    }
    const summary = this.shownAt(at);
    const key = JSON.stringify(summary);
    if (key === this.lastReported && force !== true) {
      return;
    }
    this.lastReported = key;
    this.parts.editing.selectionChanged(summary);
  }
}
