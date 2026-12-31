// What the user is in the middle of, for a host that has to wait.

import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class Activity extends Part<Viewport> {
  private composing = false;
  private pressed = false;

  private readonly onRelease = () => {
    this.pressed = false;
  };

  private listen() {
    const root = this.context.root;
    const early = { capture: true, passive: true };
    // some keyboards end a composition without telling
    const composes = (event: InputEvent | KeyboardEvent) => {
      this.composing = event.isComposing;
    };
    this.context.listen(
      root,
      "input",
      composes as (event: Event) => void,
      true,
    );
    this.context.listen(root, "keydown", composes, true);
    this.context.listen(
      root,
      "compositionstart",
      () => {
        this.composing = true;
      },
      true,
    );
    (["compositionend", "focusout"] as const).forEach((type) => {
      this.context.listen(
        root,
        type,
        () => {
          this.composing = false;
        },
        true,
      );
    });
    this.context.listen(
      root,
      "pointerdown",
      () => {
        this.pressed = true;
      },
      early,
    );
    // a release outside the window comes to nobody
    this.context.listen(
      root,
      "pointermove",
      (event) => {
        this.pressed = this.pressed && event.buttons !== 0;
      },
      early,
    );
    this.context.listen(window, "pointerup", this.onRelease, true);
    this.context.listen(window, "pointercancel", this.onRelease, true);
    this.context.listen(window, "dragend", this.onRelease, true);
  }

  start() {
    this.listen();
    this.api.getActivity = () => {
      const selection = this.context.selection();
      return {
        composing: this.composing,
        pressed: this.pressed,
        swipeable:
          !this.composing &&
          (selection === null || selection.isCollapsed) &&
          !this.api.editing?.getTool() &&
          !this.api.annotation?.getTool() &&
          !this.api.presentation?.state(),
      };
    };
  }
}
