// One run of a slide show, from its start to its stop. The shown slide is a
// copy in an overlay outside the body, so the view, its zoom, edits and
// selection stay as they are.

import type { PresentationState } from "../../page-api";
import { Part } from "../lifecycle.ts";
import type { Stop } from "../lifecycle.ts";
import type { Presentation } from "./presentation.ts";
import { buildFrames, buildsOf, movesOf, transitionOf } from "./transitions.ts";
import type { Build, Transition } from "./transitions.ts";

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

function still(): boolean {
  return window.matchMedia("(prefers-reduced-motion: reduce)").matches;
}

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

export class Show extends Part<Presentation> {
  private readonly overlay = document.createElement("div");
  // The slide's box, fitted to the window and centred; each shown slide is a
  // layer in it, which a transition moves.
  private readonly screen = document.createElement("div");
  private layer: HTMLElement | null = null;
  // the copy in `layer`
  private slide: HTMLElement | null = null;
  index = -1;

  // the shown slide's builds: how many clicks they take, how many are played,
  // and each target with its list
  private steps = 0;
  private stepped = 0;
  private builds: Build[] = [];

  // the seconds after which the shown slide goes on by itself, or null
  private advance: number | null = null;
  private timer: Stop | null = null;
  // what a slide that loads or comes in compares, to know it is still wanted
  private token: object | null = null;

  // What plays now. Chrome before 84, which Android 8 to 11 ship, has neither
  // `getAnimations` nor `finished`.
  private readonly playing: Animation[] = [];

  // A tap on the left third goes back, anywhere else forward; a swipe goes
  // the way it is drawn.
  private down: { x: number; y: number } | null = null;

  private readonly overflow = document.documentElement.style.overflow;
  private listening: Stop[] = [];

  /// Covers the window, black until a slide is shown.
  open() {
    // the styles of the document, but not its zoom
    this.overlay.className = this.context.styledBy("odr-presentation");
    this.overlay.setAttribute(
      "style",
      "position:fixed;top:0;right:0;bottom:0;left:0;z-index:2147483647;" +
        "overflow:hidden;zoom:1;" +
        "background:#000!important;user-select:none;-webkit-user-select:none;" +
        "touch-action:none",
    );
    this.screen.setAttribute(
      "style",
      "position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);" +
        "overflow:hidden",
    );
    this.overlay.appendChild(this.screen);
    this.overlay.addEventListener("pointerdown", this.onDown);
    this.overlay.addEventListener("pointerup", this.onUp);
    document.documentElement.appendChild(this.overlay);
    document.documentElement.style.overflow = "hidden";
    this.context.root.setAttribute("data-odr-presenting", "");
    this.listening = [
      this.context.listen(window, "keydown", this.onKey, true),
      this.context.listen(window, "beforeinput", onInput, true),
      this.context.listen(window, "resize", this.fit),
    ];
  }

  close() {
    this.token = null;
    this.settle();
    this.listening.forEach((stop) => stop());
    this.overlay.remove();
    const page = document.documentElement;
    page.style.overflow = this.overflow;
    if (page.getAttribute("style") === "") {
      page.removeAttribute("style");
    }
    this.context.root.removeAttribute("data-odr-presenting");
  }

  state(): PresentationState {
    return {
      running: true,
      slide: this.index,
      step: this.stepped,
      steps: this.steps,
    };
  }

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

  private readonly fit = () => {
    if (this.slide === null) {
      return;
    }
    const width = this.slide.offsetWidth;
    const height = this.slide.offsetHeight;
    const scale = Math.min(
      window.innerWidth / width,
      window.innerHeight / height,
    );
    this.screen.style.width = `${width * scale}px`;
    this.screen.style.height = `${height * scale}px`;
    const layers = this.screen.children;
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
    const moves = movesOf(transition, to);
    const ends: Promise<void>[] = [];
    if (moves.to !== undefined) {
      ends.push(this.animate(to, moves.to, timing));
    }
    if (moves.from !== undefined) {
      if (moves.to === undefined) {
        // it uncovers the other, so it lies above
        this.screen.appendChild(from);
      }
      ends.push(this.animate(from, moves.from, timing));
    }
    return Promise.all(ends);
  }

  // Ends what the last slide still plays, so a quick step does not wait, and
  // leaves only its layer.
  private settle() {
    this.timer?.();
    this.timer = null;
    this.playing.splice(0).forEach((animation) => {
      animation.finish();
    });
    Array.from(this.screen.children).forEach((layer) => {
      if (layer !== this.layer) {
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
        seconds = Math.max(seconds, animation.delay + animation.duration);
        this.animate(build.target, buildFrames(animation, this.slide!), {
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

  /// Shows slide @p i; going on, with the transition it comes in by, else, at
  /// its end, every build played.
  goTo(i: number, forward?: boolean, end?: boolean): Promise<void> {
    this.settle();
    this.index = i;
    this.steps = this.stepped = 0;
    this.builds = [];
    const page = this.owner.pages[i];
    const token = (this.token = {});
    // the view follows, so stopping leaves it at the slide shown last
    this.api.setPage?.(i);
    const ready = this.parts.chunks?.load(page) ?? Promise.resolve();
    return ready
      .catch(() => {})
      .then(() => {
        if (this.token !== token) {
          return;
        }
        this.settle();
        const from = this.layer;
        const to = (this.layer = copy(page));
        this.slide = to.firstChild as HTMLElement;
        this.builds = buildsOf(to);
        this.steps = Number(page.getAttribute("data-odr-steps")) || 0;
        this.stepped = end ? this.steps : 0;
        this.arrange(end ? this.steps : -1);
        this.screen.appendChild(to);
        this.fit();
        this.owner.changed();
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
          if (this.token !== token) {
            return;
          }
          this.settle();
          this.arm(end ? 0 : this.build(0));
        });
      });
  }

  /// A build on or back, else the next or the last slide, which going back
  /// shows with its builds played. False past either end.
  step(direction: number): boolean {
    const to = this.stepped + direction;
    if (to >= 0 && to <= this.steps) {
      // A transition finishing now must not replay step 0 over this step.
      this.token = {};
      this.settle();
      this.stepped = to;
      if (direction > 0) {
        this.arm(this.build(to));
      } else {
        this.arrange(to);
      }
      this.owner.changed();
      return true;
    }
    const next = this.owner.reach(this.index + direction, direction);
    if (next < 0) {
      return false;
    }
    this.goTo(next, direction > 0, direction < 0);
    return true;
  }

  private readonly onKey = (event: KeyboardEvent) => {
    if (event.altKey || event.ctrlKey || event.metaKey) {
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
        this.jump(0, 1);
        break;
      case "End":
        this.jump(this.owner.pages.length - 1, -1);
        break;
      case "Escape":
        this.owner.stop();
        break;
      default:
        handled = false;
    }
    if (handled) {
      swallow(event);
    }
  };

  private jump(i: number, direction: number) {
    const to = this.owner.reach(i, direction);
    if (to >= 0) {
      this.goTo(to);
    }
  }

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
}
