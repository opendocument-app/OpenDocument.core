// `odr.readAloud`. The host speaks; the page walks its own text, a block at a
// time, and highlights what the host says it is at
// (`docs/design/read-aloud.md`).

import { Installed } from "../lifecycle.ts";
import { Painting } from "./painting.ts";
import { ReadingStart } from "./reading-start.ts";
import { Reading } from "./reading.ts";

export class ReadAloud extends Installed {
  /// Null while nothing is read.
  reading: Reading | null = null;
  readonly painting = new Painting(this);
  private readonly readingStart = new ReadingStart(this);

  readonly stop = () => {
    this.reading?.end();
    this.reading = null;
    this.painting.clear();
  };

  start() {
    this.painting.start();
    this.context.own(this.stop);
    this.api.readAloud = {
      start: (from, options) => {
        this.stop();
        const root = this.readingStart.rootOf();
        this.reading = new Reading(this, root, !!options?.continuous);
        this.reading.begin(this.readingStart.nodeFor(root, from));
        return true;
      },
      next: () => this.reading?.skip() ?? false,
      previous: () => this.reading?.back() ?? false,
      stop: this.stop,
      progress: (id, begin, end) =>
        this.reading?.progress(id, begin, end) ?? false,
      done: (id) => this.reading?.done(id) ?? false,
      current: () => {
        const current = this.reading?.current;
        return current ? { id: current.id, text: current.text } : null;
      },
    };
  }
}
