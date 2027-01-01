// `odr.presentation`: a slide show of the view's slides; see
// `docs/design/presentation-mode.md`.

import { Installed } from "../lifecycle.ts";
import { Show } from "./show.ts";

/// The one with a show, which a show of another document ends.
let running: Presentation | null = null;

export class Presentation extends Installed {
  readonly pages = this.context.root.getElementsByClassName("odr-page");
  private show: Show | null = null;

  /// The slide a show reaches from @p i going @p direction, @p i itself if it
  /// is not hidden; -1 past either end.
  reach(i: number, direction: number): number {
    while (this.pages[i]?.hasAttribute("data-odr-hidden")) {
      i += direction;
    }
    return this.pages[i] === undefined ? -1 : i;
  }

  changed() {
    this.context.emit(
      "onPresentationChange",
      this.show?.state() ?? { running: false },
    );
  }

  private readonly begin = (slide?: number): boolean => {
    const from =
      typeof slide === "number" ? slide : (this.api.getPage?.() ?? 0);
    let first = this.reach(from, 1);
    if (first < 0) {
      first = this.reach(this.pages.length - 1, -1);
    }
    if (first < 0) {
      return false;
    }
    if (this.show === null) {
      running?.stop();
      running = this;
      this.show = new Show(this);
      this.show.open();
    }
    this.show.goTo(first);
    return true;
  };

  readonly stop = (): boolean => {
    const show = this.show;
    if (show === null) {
      return false;
    }
    running = this.show = null;
    show.close();
    // the overlay hid the place from the view, which loses it in a resize; on
    // destroy the view ended first
    if (!this.context.ended) {
      this.api.setPage?.(show.index);
    }
    this.changed();
    return true;
  };

  start() {
    this.context.own(() => {
      this.stop();
    });
    this.api.presentation = {
      start: this.begin,
      stop: this.stop,
      next: () => this.show?.step(1) ?? false,
      previous: () => this.show?.step(-1) ?? false,
      state: () => this.show?.state() ?? null,
    };
  }
}
