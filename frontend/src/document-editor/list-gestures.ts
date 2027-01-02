// Making a list, and moving in one.

import type { FormatStyle } from "../../page-api";
import { isCollapsed, pointIn } from "./caret.ts";
import {
  deepestFor,
  definitionOf,
  isItem,
  listOf,
  paragraphsOfList,
  shiftOf,
  styleNameOf,
  topListOf,
} from "./lists.ts";
import type { ParagraphList } from "./lists.ts";
import { indentOf } from "./model.ts";
import type { Span } from "./model.ts";
import { isOrdered } from "./numbering.ts";
import { setParagraphStyle } from "./styles.ts";
import { centimetres } from "./values.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

export class ListGestures extends Part<DocumentEditor> {
  /// Puts @p paragraph into @p list for a gesture. A new list stands where the
  /// paragraph or the list it was in stood; in a text document the paragraph
  /// loses its own indents, which would win over the level's.
  enterList(paragraph: HTMLElement, list: ParagraphList) {
    const enters = !isItem(paragraph.parentElement);
    const loses =
      enters &&
      this.owner.model.offers("data-odr-formats", "indent") &&
      paragraph.closest("[data-odr-page]") === null;
    const into = { ...list };
    if (!enters) {
      into.indent = shiftOf(paragraph);
    } else if (loses && indentOf(paragraph) !== 0) {
      into.indent = centimetres(indentOf(paragraph));
    }
    const step = this.owner.listChanges.setParagraphList(paragraph, into);
    if (loses && step !== null) {
      this.owner.history.perform(
        setParagraphStyle(paragraph, { indent: null, firstLine: null }),
      );
    }
    this.owner.history.perform(step);
  }

  /// The paragraphs a `format` of @p style's `list` or `level` changes: on a
  /// collapsed caret in a list a list type switches the whole list. Null
  /// where the core would refuse one of them; only the first needs checking,
  /// as each after it follows the one before.
  listTargets(paragraphs: HTMLElement[], style: FormatStyle, at: Span) {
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
      const definition = this.owner.lists.definitionFor(paragraphs[0], want);
      if (
        definition?.levels[style.level] === undefined ||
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
  listFor(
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
      const definition = this.owner.lists.definitionFor(paragraph, {
        type,
        level,
      });
      level = Math.min(level, deepestFor(paragraph, definition!.style));
    }
    if (current?.type === type && current.level === level) {
      return undefined;
    }
    return { type, level };
  }

  /// Puts the selection back on @p at after its paragraphs moved.
  reselect(at: Span) {
    this.owner.lists.writeDue();
    if (at.start.run === null || at.end.run === null) {
      this.owner.edits.restore(at.start);
      return;
    }
    const range = document.createRange();
    range.setStart(...pointIn(at.start));
    range.setEnd(...pointIn(at.end));
    this.owner.model.selectSource(range);
  }

  /// Moves the listed paragraphs @p paragraphs a level deeper, or higher
  /// where @p delta is -1, out of their list from the top level: Tab and
  /// Shift+Tab.
  shiftLevels(paragraphs: HTMLElement[], delta: number, at: Span) {
    this.owner.history.beginGesture();
    const first = listOf(paragraphs[0]);
    if (
      delta > 0 &&
      deepestFor(paragraphs[0], styleNameOf(topListOf(paragraphs[0]))) <
        first!.level + 1
    ) {
      this.owner.model.refuse("range", at);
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
        const shown =
          definition === null ? undefined : definition.levels[level];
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
      this.owner.history.perform(
        this.owner.listChanges.setParagraphList(paragraph, list),
      );
    });
    this.reselect(at);
    return true;
  }
}
