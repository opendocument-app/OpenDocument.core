// The selection an edit starts and ends with, which undo and redo go back to.

import type { Boundary, SourceSelection } from "../odr.ts";
import { placeOf, pointIn } from "./caret.ts";
import type { Place } from "./model.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// A selection between places of the document's own elements.
interface PlaceSelection {
  anchor: Place;
  focus: Place;
}

/// The selection a step goes back to, as the view or `plainView` took it.
export type StepSelection = SourceSelection | PlaceSelection;

/// What an edit asks of the view, or of `plainView` without one.
interface SelectionView {
  begin(): void;
  end(): void;
  capture(): StepSelection | null;
  restore(selection?: StepSelection | null): void;
}

function sourcePointOf(place: Place) {
  return { element: place.run ?? place.paragraph, offset: place.offset };
}

export class StepSelections extends Part<DocumentEditor> {
  // the selection in the document's own elements, where no view projects them
  private readonly plainView: SelectionView = {
    begin() {},
    end() {},
    capture: () => {
      const at = this.context.selection();
      if (at === null || at.anchorNode === null) {
        return null;
      }
      const anchor = placeOf(at.anchorNode, at.anchorOffset, "start");
      const focus = placeOf(at.focusNode!, at.focusOffset, "end");
      return anchor && focus ? { anchor, focus } : null;
    },
    restore(at: PlaceSelection | null | undefined) {
      if (!at) {
        return;
      }
      const point = (place: Place): Boundary =>
        place.run === null ? [place.paragraph, 0] : pointIn(place);
      const a = point(at.anchor);
      const f = point(at.focus);
      window.getSelection()!.setBaseAndExtent(a[0], a[1], f[0], f[1]);
    },
  };

  view(): SelectionView {
    return this.owner.model.viewAdapter() ?? this.plainView;
  }

  /// Puts the selection back to @p at. The page may have been paginated or
  /// not when it was taken, whatever it is now.
  restore(at: StepSelection | null | undefined) {
    if (!at) {
      return;
    }
    if (!("run" in at.anchor)) {
      this.parts.documentView!.restore(at as SourceSelection);
      return;
    }
    const places = at as PlaceSelection;
    const view = this.owner.model.viewAdapter();
    if (view) {
      view.restore({
        anchor: sourcePointOf(places.anchor),
        focus: sourcePointOf(places.focus),
      });
    } else {
      this.plainView.restore(places);
    }
  }
}
