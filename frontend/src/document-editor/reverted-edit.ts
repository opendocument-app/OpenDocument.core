// An edit the browser writes although the editor does it: an old Chrome lets
// no key be cancelled, and WebKit does not ask before each.

import type { Span } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

interface Edit {
  type: string;
  at: Span | null;
}

/// Puts back what @p records changed, the last first.
function revert(records: MutationRecord[]) {
  for (const record of records.slice().reverse()) {
    const target = record.target;
    if (record.type === "characterData") {
      (target as CharacterData).data = record.oldValue!;
    } else if (record.type === "attributes") {
      const name = record.attributeName!;
      if (record.oldValue === null) {
        (target as Element).removeAttribute(name);
      } else {
        (target as Element).setAttribute(name, record.oldValue);
      }
    } else {
      record.addedNodes.forEach((node) => target.removeChild(node));
      record.removedNodes.forEach((node) =>
        target.insertBefore(node, record.nextSibling),
      );
    }
  }
}

export class RevertedEdit extends Part<DocumentEditor> {
  private finish: (() => Edit) | null = null;
  /// Ends a watch: the browser asks for the edit after all.
  stop = () => {};

  /// Whether the browser writes what the `beforeinput` @p event announces, and
  /// more than text inside a run, which is recorded as it stands.
  reshapes(event: InputEvent) {
    const type = event.inputType;
    return (
      !event.cancelable &&
      !type.includes("Composition") &&
      (type === "insertParagraph" ||
        type === "insertLineBreak" ||
        type.startsWith("delete"))
    );
  }

  /// Watches the browser write the edit of @p type at @p at, which it does
  /// before its `input` or not at all.
  watch(type: string, at: Span | null) {
    this.stop();
    const records: MutationRecord[] = [];
    const observer = new MutationObserver((some) => {
      records.push(...some);
    });
    observer.observe(this.owner.model.root, {
      subtree: true,
      childList: true,
      characterDataOldValue: true,
      attributeOldValue: true,
    });
    const selection = window.getSelection()!;
    const anchor = selection.anchorNode;
    const anchorOffset = selection.anchorOffset;
    const focus = selection.focusNode;
    const focusOffset = selection.focusOffset;
    const over = this.context.timeout(() => this.stop(), 0);
    this.stop = () => {
      over();
      observer.disconnect();
      this.finish = null;
      this.stop = () => {};
    };
    this.finish = () => {
      records.push(...observer.takeRecords());
      this.stop();
      revert(records);
      if (anchor !== null && focus !== null) {
        selection.setBaseAndExtent(anchor, anchorOffset, focus, focusOffset);
      }
      return { type, at };
    };
  }

  /// Takes back what the browser wrote since `watch`. The answer is the edit
  /// left to do, null where none was watched.
  takeBack(): Edit | null {
    return this.finish === null ? null : this.finish();
  }
}
