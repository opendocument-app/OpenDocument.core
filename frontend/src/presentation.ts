// A slide show of the view's slides; see docs/design/presentation-mode.md.
// The shown slide is a copy in an overlay outside the body, so the view, its
// zoom, edits and selection stay as they are.

import type { PresentationState } from "../page-api";
import { Installed } from "./lifecycle.ts";
import type { Stop } from "./lifecycle.ts";
import { define } from "./odr.ts";

type Direction = "left" | "right" | "up" | "down";

/// `data-odr-transition` of a slide: how it comes in, in seconds, and after
/// how many the next one follows.
interface Transition {
  effect: string;
  duration: number;
  direction?: Direction;
  blades?: number;
  reverse?: boolean;
  after?: number;
}

/// An entry of `data-odr-animation`, times in seconds.
interface BuildEffect {
  step: number;
  kind: "entrance" | "emphasis" | "exit";
  effect: string;
  direction?: Direction;
  delay: number;
  duration: number;
}

interface Build {
  target: HTMLElement;
  list: BuildEffect[];
}

// A copy of @p page that no script of the view takes for one of its own.
function copy(page: Element): HTMLElement {
  const clone = page.cloneNode(true) as HTMLElement;
  clone.classList.remove("odr-page", "odr-page-current", "odr-chunk");
  clone.removeAttribute("data-odr-page");
  const editable = clone.querySelectorAll("[contenteditable]");
  for (const element of editable) {
    element.removeAttribute("contenteditable");
  }
  for (const handles of clone.querySelectorAll(".odr-frame-handles")) {
    handles.remove();
  }
  clone.style.position = "absolute";
  clone.style.left = "0";
  clone.style.top = "0";
  clone.style.margin = "0";
  clone.style.transformOrigin = "0 0";
  const layer = document.createElement("div");
  layer.setAttribute(
    "style",
    "position:absolute;top:0;right:0;bottom:0;left:0;overflow:hidden",
  );
  layer.appendChild(clone);
  return layer;
}

function transitionOf(page: Element): Transition | null {
  try {
    return JSON.parse(page.getAttribute("data-odr-transition") ?? "null");
  } catch {
    return null;
  }
}

const offsets = {
  left: ["-100%", "0"],
  right: ["100%", "0"],
  up: ["0", "-100%"],
  down: ["0", "100%"],
};

// what a wipe has not uncovered yet, as it moves each way
const wipes = {
  left: "inset(0 0 0 100%)",
  right: "inset(0 100% 0 0)",
  up: "inset(100% 0 0 0)",
  down: "inset(0 0 100% 0)",
};

// what grows from the middle, closed and open over the whole slide
const irises: { [effect: string]: [string, string] } = {
  box: ["inset(50%)", "inset(0)"],
  diamond: [
    "polygon(50% 50%, 50% 50%, 50% 50%, 50% 50%)",
    "polygon(50% -50%, 150% 50%, 50% 150%, -50% 50%)",
  ],
  circle: ["circle(0 at 50% 50%)", "circle(71% at 50% 50%)"],
};

// Clips @p layer to @p blades opening around its middle, clockwise from the
// top; a wedge opens to both sides.
function turning(
  layer: HTMLElement,
  blades: number,
  wedge: boolean,
  reverse: boolean,
): Keyframe[] {
  const x = layer.offsetWidth / 2;
  const y = layer.offsetHeight / 2;
  // a quarter turn between two points still passes outside the corners
  const radius = 2 * Math.hypot(x, y);
  const blade = (2 * Math.PI) / blades;
  const frames = 24;
  return Array.from({ length: frames + 1 }, (_, frame) => {
    const points: string[] = [];
    for (let i = 0; i < blades; ++i) {
      points.push(`${x}px ${y}px`);
      for (let j = 0; j <= 4; ++j) {
        const angle =
          blade * i + ((blade * frame) / frames) * (j / 4 - (wedge ? 0.5 : 0));
        const right = radius * Math.sin(angle) * (reverse && !wedge ? -1 : 1);
        const up = radius * Math.cos(angle) * (reverse && wedge ? -1 : 1);
        points.push(`${x + right}px ${y - up}px`);
      }
    }
    return { clipPath: `polygon(${points.join()})` };
  });
}

function negate(offset: string): string {
  return offset === "0"
    ? "0"
    : offset.startsWith("-")
      ? offset.slice(1)
      : `-${offset}`;
}

function still(): boolean {
  return window.matchMedia("(prefers-reduced-motion: reduce)").matches;
}

function buildsOf(layer: Element): Build[] {
  return Array.from(
    layer.querySelectorAll<HTMLElement>("[data-odr-animation]"),
    (target) => {
      let list: BuildEffect[] = [];
      try {
        list = JSON.parse(target.getAttribute("data-odr-animation")!);
      } catch {}
      return { target, list };
    },
  );
}

const opposite: Record<Direction, Direction> = {
  left: "right",
  right: "left",
  up: "down",
  down: "up",
};

// Typing would edit the view behind the show, where its caret still is. A
// composition cannot be stopped, so the editor has to hear of it.
function onInput(event: InputEvent) {
  if (event.cancelable) {
    swallow(event);
  }
}

function swallow(event: Event) {
  event.preventDefault();
  event.stopImmediatePropagation();
}

/// The show that runs, which another document's ends.
let running: Presentation | null = null;

export class Presentation extends Installed {
  private readonly pages = this.context.root.getElementsByClassName("odr-page");
  private overlay: HTMLElement | null = null;
  private shown: HTMLElement | null = null;
  private index = -1;

  // the shown slide's builds: how many clicks they take, how many are played,
  // and each target with its list
  private steps = 0;
  private stepped = 0;
  private builds: Build[] = [];

  // the seconds after which the shown slide goes on by itself, or null
  private advance: number | null = null;
  private showing: object | null = null;
  private overflow = "";
  // what listens to the window while a show runs
  private listening: Stop[] = [];

  // The slide's box, fitted to the window and centred; each shown slide is a
  // layer in it, which a transition moves.
  private screen: HTMLElement | null = null;
  private current: HTMLElement | null = null;
  private timer: Stop | null = null;

  // What plays now. Chrome before 84, which Android 8 to 11 ship, has neither
  // `getAnimations` nor `finished`.
  private readonly playing: Animation[] = [];

  // A tap on the left third goes back, anywhere else forward; a swipe goes
  // the way it is drawn.
  private down: { x: number; y: number } | null = null;

  // @p playing is how long the builds of the step take, which go first.
  private arm(playing: number) {
    if (this.advance !== null) {
      this.timer = this.context.timeout(
        () => {
          this.step(1);
        },
        Math.max(this.advance, playing) * 1000,
      );
    }
  }

  private shows(i: number): boolean {
    return (
      this.pages[i] !== undefined &&
      !this.pages[i].hasAttribute("data-odr-hidden")
    );
  }

  // The slide a show reaches from @p i going @p direction, @p i itself if it
  // is not hidden; -1 past either end.
  private reach(i: number, direction: number): number {
    while (this.pages[i] !== undefined && !this.shows(i)) {
      i += direction;
    }
    return this.pages[i] === undefined ? -1 : i;
  }

  private readonly state = (): PresentationState | null =>
    this.overlay === null
      ? null
      : {
          running: true,
          slide: this.index,
          step: this.stepped,
          steps: this.steps,
        };

  private changed() {
    this.context.emit(
      "onPresentationChange",
      this.state() ?? { running: false },
    );
  }

  private readonly fit = () => {
    if (this.shown === null) {
      return;
    }
    const width = this.shown.offsetWidth;
    const height = this.shown.offsetHeight;
    const scale = Math.min(
      window.innerWidth / width,
      window.innerHeight / height,
    );
    this.screen!.style.width = `${width * scale}px`;
    this.screen!.style.height = `${height * scale}px`;
    const layers = this.screen!.children;
    for (const layer of layers) {
      (layer.firstChild as HTMLElement).style.transform = `scale(${scale})`;
    }
  };

  // Resolves once the animation ends, or is ended.
  private animate(
    element: Element,
    keyframes: Keyframe[],
    timing: KeyframeAnimationOptions,
  ): Promise<void> {
    const animation = element.animate(keyframes, timing);
    this.playing.push(animation);
    return new Promise((resolve) => {
      animation.onfinish = animation.oncancel = () => {
        const i = this.playing.indexOf(animation);
        if (i >= 0) {
          this.playing.splice(i, 1);
        }
        resolve();
      };
    });
  }

  // Plays @p transition from the layer @p from to @p to; resolves at its end.
  private play(
    transition: Transition,
    from: HTMLElement,
    to: HTMLElement,
  ): Promise<void[]> {
    const timing = {
      duration: transition.duration * 1000,
      easing: "ease-in-out",
    };
    const to_ = offsets[transition.direction!] || offsets.left;
    const shift = `translate(${to_[0]},${to_[1]})`;
    const back = `translate(${negate(to_[0])},${negate(to_[1])})`;
    const ends: Promise<void>[] = [];
    const move = (layer: HTMLElement, keyframes: Keyframe[]) => {
      ends.push(this.animate(layer, keyframes, timing));
    };
    switch (transition.effect) {
      case "fade":
        move(to, [{ opacity: 0 }, { opacity: 1 }]);
        break;
      case "push":
        move(to, [{ transform: back }, { transform: "none" }]);
        move(from, [{ transform: "none" }, { transform: shift }]);
        break;
      case "cover":
        move(to, [{ transform: back }, { transform: "none" }]);
        break;
      case "uncover":
        this.screen!.appendChild(from);
        move(from, [{ transform: "none" }, { transform: shift }]);
        break;
      case "wipe":
        move(to, [
          { clipPath: wipes[transition.direction!] || wipes.left },
          { clipPath: "inset(0)" },
        ]);
        break;
      case "split":
        move(to, [
          { clipPath: "inset(0 50% 0 50%)" },
          { clipPath: "inset(0)" },
        ]);
        break;
      case "zoom":
        move(to, [
          { transform: "scale(0)", opacity: 0 },
          { transform: "none", opacity: 1 },
        ]);
        break;
      case "box":
      case "diamond":
      case "circle": {
        const closed = { clipPath: irises[transition.effect][0] };
        const open = { clipPath: irises[transition.effect][1] };
        if (transition.reverse) {
          this.screen!.appendChild(from);
          move(from, [open, closed]);
        } else {
          move(to, [closed, open]);
        }
        break;
      }
      case "wheel":
      case "wedge":
        move(
          to,
          turning(
            to,
            transition.blades || 1,
            transition.effect === "wedge",
            transition.reverse === true,
          ),
        );
        break;
    }
    return Promise.all(ends);
  }

  // Ends what the last slide still plays, so a quick step does not wait, and
  // leaves only its layer.
  private settle() {
    this.timer?.();
    this.timer = null;
    if (this.screen === null) {
      return;
    }
    this.playing.splice(0).forEach((animation) => {
      animation.finish();
    });
    Array.from(this.screen.children).forEach((layer) => {
      if (layer !== this.current) {
        layer.remove();
      }
    });
  }

  // Shows each target as it is once step @p last has played; -1 is before
  // the slide's own builds.
  private arrange(last: number) {
    this.builds.forEach((build) => {
      let visible: boolean | null = null;
      build.list.forEach((animation) => {
        if (animation.kind === "emphasis") {
          return;
        }
        visible ??= animation.kind !== "entrance";
        if (animation.step <= last) {
          visible = animation.kind === "entrance";
        }
      });
      build.target.style.visibility = visible === false ? "hidden" : "";
    });
  }

  // The keyframes that bring a target in by @p effect going @p direction.
  private entrance(
    effect: string,
    direction: Direction | undefined,
  ): Keyframe[] | null {
    const width = this.shown!.offsetWidth;
    const height = this.shown!.offsetHeight;
    const away = {
      left: `${width}px 0`,
      right: `${-width}px 0`,
      up: `0 ${height}px`,
      down: `0 ${-height}px`,
    };
    switch (effect) {
      case "fade":
        return [{ opacity: 0 }, { opacity: 1 }];
      case "fly":
        return [
          { translate: away[direction!] || away.up },
          { translate: "0 0" },
        ];
      case "wipe":
        return [
          { clipPath: wipes[direction!] || wipes.right },
          { clipPath: "inset(0)" },
        ];
      case "split":
        return [{ clipPath: "inset(0 50% 0 50%)" }, { clipPath: "inset(0)" }];
      case "zoom":
        return [{ scale: "0" }, { scale: "1" }];
    }
    return null;
  }

  // Plays the builds of step @p n, and leaves the slide as it is after it.
  // Answers the seconds they take.
  private build(n: number): number {
    let seconds = 0;
    this.arrange(n);
    if (still()) {
      return seconds;
    }
    this.builds.forEach((build) => {
      build.list.forEach((animation) => {
        if (animation.step !== n || animation.kind === "emphasis") {
          return;
        }
        const exit = animation.kind === "exit";
        let keyframes = this.entrance(
          animation.effect,
          exit ? opposite[animation.direction!] : animation.direction,
        );
        if (keyframes === null) {
          keyframes = [{ visibility: "hidden" }, { visibility: "visible" }];
        } else {
          keyframes.forEach((keyframe) => {
            keyframe.visibility = "visible";
          });
        }
        if (exit) {
          keyframes.reverse();
        }
        seconds = Math.max(seconds, animation.delay + animation.duration);
        this.animate(build.target, keyframes, {
          duration: Math.max(animation.duration * 1000, 1),
          delay: animation.delay * 1000,
          easing: "ease-out",
          // an entrance waits unseen for its delay, an exit seen
          fill: "backwards",
        });
      });
    });
    return seconds;
  }

  // Shows slide @p i; going on, with the transition it comes in by, else, at
  // its end, every build played.
  private show(i: number, forward?: boolean, end?: boolean): Promise<void> {
    this.settle();
    this.index = i;
    this.steps = this.stepped = 0;
    this.builds = [];
    const page = this.pages[i];
    // the view follows, so stopping leaves it at the slide shown last
    if (typeof this.api.setPage === "function") {
      this.api.setPage(i);
    }
    const token = (this.showing = {});
    const ready =
      this.api.chunks && typeof this.api.chunks.load === "function"
        ? this.api.chunks.load(page)
        : Promise.resolve();
    return ready
      .catch(() => {})
      .then(() => {
        if (this.showing !== token || this.overlay === null) {
          return;
        }
        this.settle();
        const from = this.current;
        const to = (this.current = copy(page));
        this.shown = to.firstChild as HTMLElement;
        this.builds = buildsOf(to);
        this.steps = Number(page.getAttribute("data-odr-steps")) || 0;
        this.stepped = end ? this.steps : 0;
        this.arrange(end ? this.steps : -1);
        this.screen!.appendChild(to);
        this.fit();
        this.changed();
        const transition = transitionOf(page);
        this.advance =
          transition !== null && typeof transition.after === "number"
            ? transition.after
            : null;
        const played =
          forward && from !== null && transition !== null && !still()
            ? this.play(transition, from, to)
            : Promise.resolve();
        return played.then(() => {
          if (this.showing !== token || this.overlay === null) {
            return;
          }
          this.settle();
          this.arm(end ? 0 : this.build(0));
        });
      });
  }

  // A build on or back, else the next or the last slide, which going back
  // shows with its builds played.
  private step(direction: number): boolean {
    if (this.overlay === null) {
      return false;
    }
    const to = this.stepped + direction;
    if (to >= 0 && to <= this.steps) {
      // A transition finishing now must not replay step 0 over this step.
      this.showing = {};
      this.settle();
      this.stepped = to;
      if (direction > 0) {
        this.arm(this.build(to));
      } else {
        this.arrange(to);
      }
      this.changed();
      return true;
    }
    const next = this.reach(this.index + direction, direction);
    if (next < 0) {
      return false;
    }
    this.show(next, direction > 0, direction < 0);
    return true;
  }

  private readonly onKey = (event: KeyboardEvent) => {
    if (
      this.overlay === null ||
      event.altKey ||
      event.ctrlKey ||
      event.metaKey
    ) {
      return;
    }
    let handled = true;
    switch (event.key) {
      case "ArrowRight":
      case "ArrowDown":
      case "PageDown":
      case " ":
      case "Enter":
        this.step(1);
        break;
      case "ArrowLeft":
      case "ArrowUp":
      case "PageUp":
      case "Backspace":
        this.step(-1);
        break;
      case "Home":
        if (this.reach(0, 1) >= 0) {
          this.show(this.reach(0, 1));
        }
        break;
      case "End":
        if (this.reach(this.pages.length - 1, -1) >= 0) {
          this.show(this.reach(this.pages.length - 1, -1));
        }
        break;
      case "Escape":
        this.api.presentation!.stop();
        break;
      default:
        handled = false;
    }
    if (handled) {
      swallow(event);
    }
  };

  private readonly onDown = (event: PointerEvent) => {
    if (event.button !== 0 || !event.isPrimary) {
      return;
    }
    this.down = { x: event.clientX, y: event.clientY };
  };

  private readonly onUp = (event: PointerEvent) => {
    if (this.down === null) {
      return;
    }
    const dx = event.clientX - this.down.x;
    const dy = event.clientY - this.down.y;
    this.down = null;
    if (Math.abs(dx) > 40 && Math.abs(dx) > Math.abs(dy)) {
      this.step(dx < 0 ? 1 : -1);
    } else if (Math.abs(dx) < 10 && Math.abs(dy) < 10) {
      this.step(event.clientX < window.innerWidth / 3 ? -1 : 1);
    }
  };

  start() {
    this.context.own(() => {
      this.api.presentation!.stop();
    });
    this.api.presentation = {
      // Shows slide @p start, the current page if none, or the next one a show
      // does not skip. False for a view without slides to show.
      start: (start) => {
        const from =
          typeof start === "number"
            ? start
            : this.api.getPage
              ? this.api.getPage()
              : 0;
        let first = this.reach(from ?? 0, 1);
        if (first < 0) {
          first = this.reach(this.pages.length - 1, -1);
        }
        if (first < 0) {
          return false;
        }
        if (this.overlay === null) {
          if (running !== null) {
            running.api.presentation!.stop();
          }
          running = this;
          this.overlay = document.createElement("div");
          // the styles of the document, but not its zoom
          this.overlay.className = this.context.styledBy("odr-presentation");
          this.overlay.setAttribute(
            "style",
            "position:fixed;top:0;right:0;bottom:0;left:0;z-index:2147483647;" +
              "overflow:hidden;zoom:1;" +
              "background:#000!important;user-select:none;-webkit-user-select:none;" +
              "touch-action:none",
          );
          this.screen = document.createElement("div");
          this.screen.setAttribute(
            "style",
            "position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);" +
              "overflow:hidden",
          );
          this.overlay.appendChild(this.screen);
          this.overlay.addEventListener("pointerdown", this.onDown);
          this.overlay.addEventListener("pointerup", this.onUp);
          document.documentElement.appendChild(this.overlay);
          this.overflow = document.documentElement.style.overflow;
          document.documentElement.style.overflow = "hidden";
          this.context.root.setAttribute("data-odr-presenting", "");
          this.listening = [
            this.context.listen(window, "keydown", this.onKey, true),
            this.context.listen(window, "beforeinput", onInput, true),
            this.context.listen(window, "resize", this.fit),
          ];
        }
        this.show(first);
        return true;
      },
      stop: () => {
        if (this.overlay === null) {
          return false;
        }
        running = null;
        this.settle();
        this.listening.forEach((stop) => stop());
        this.overlay.remove();
        this.overlay =
          this.screen =
          this.current =
          this.shown =
          this.showing =
            null;
        const page = document.documentElement;
        page.style.overflow = this.overflow;
        if (page.getAttribute("style") === "") {
          page.removeAttribute("style");
        }
        this.context.root.removeAttribute("data-odr-presenting");
        // the overlay hid the place from the view, which loses it in a resize;
        // on destroy the view ended first
        if (!this.context.ended && typeof this.api.setPage === "function") {
          this.api.setPage(this.index);
        }
        this.changed();
        return true;
      },
      next: () => this.step(1),
      previous: () => this.step(-1),
      state: this.state,
    };
  }
}

define({
  name: "presentation",
  install(context) {
    // the column of slides, which a text and a drawing have too
    const slides = context.find(":scope>.odr-pages:not([data-odr-pagination])");
    if (slides !== null && !context.root.hasAttribute("data-odr-drawing")) {
      new Presentation(context).start();
    }
  },
});
