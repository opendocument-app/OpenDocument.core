// A slide show of the view's slides; see docs/design/presentation-mode.md.
// The shown slide is a copy in an overlay outside the body, so the view, its
// zoom, edits and selection stay as they are.

import type { PresentationState } from "../page-api";
import { odr } from "./odr.ts";

type Direction = "left" | "right" | "up" | "down";

/// `data-odr-transition` of a slide: how it comes in, in seconds, and after
/// how many the next one follows.
interface Transition {
  effect: string;
  duration: number;
  direction?: Direction;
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

const pages = document.getElementsByClassName("odr-page");

let overlay: HTMLElement | null = null;
let shown: HTMLElement | null = null;
let index = -1;
// the shown slide's builds: how many clicks they take, how many are played,
// and each target with its list
let steps = 0;
let stepped = 0;
let builds: Build[] = [];
// the seconds after which the shown slide goes on by itself, or null
let advance: number | null = null;

// @p playing is how long the builds of the step take, which go first.
function arm(playing: number) {
  if (advance !== null)
    timer = setTimeout(
      () => {
        step(1);
      },
      Math.max(advance, playing) * 1000,
    );
}
let showing: object | null = null;
let overflow = "";

function shows(i: number): boolean {
  return pages[i] !== undefined && !pages[i].hasAttribute("data-odr-hidden");
}

// The slide a show reaches from @p i going @p direction, @p i itself if it
// is not hidden; -1 past either end.
function reach(i: number, direction: number): number {
  while (pages[i] !== undefined && !shows(i)) i += direction;
  return pages[i] === undefined ? -1 : i;
}

function state(): PresentationState | null {
  return overlay === null
    ? null
    : { running: true, slide: index, step: stepped, steps };
}

function changed() {
  if (typeof odr.onPresentationChange === "function")
    odr.onPresentationChange(state() || { running: false });
}

// The slide's box, fitted to the window and centred; each shown slide is a
// layer in it, which a transition moves.
let screen: HTMLElement | null = null;
let current: HTMLElement | null = null;
let timer = 0;

function fit() {
  if (shown === null) return;
  const width = shown.offsetWidth;
  const height = shown.offsetHeight;
  const scale = Math.min(
    window.innerWidth / width,
    window.innerHeight / height,
  );
  screen!.style.width = `${width * scale}px`;
  screen!.style.height = `${height * scale}px`;
  const layers = screen!.children;
  for (let i = 0; i < layers.length; ++i)
    (layers[i].firstChild as HTMLElement).style.transform = `scale(${scale})`;
}

// A copy of @p page that no script of the view takes for one of its own.
function copy(page: Element): HTMLElement {
  const clone = page.cloneNode(true) as HTMLElement;
  clone.classList.remove("odr-page", "odr-page-current", "odr-chunk");
  clone.removeAttribute("data-odr-page");
  const editable = clone.querySelectorAll("[contenteditable]");
  for (let i = 0; i < editable.length; ++i)
    editable[i].removeAttribute("contenteditable");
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
  } catch (e) {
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

// What plays now. Chrome before 84, which Android 8 to 11 ship, has neither
// `getAnimations` nor `finished`.
const playing: Animation[] = [];

// Resolves once the animation ends, or is ended.
function animate(
  element: Element,
  keyframes: Keyframe[],
  timing: KeyframeAnimationOptions,
): Promise<void> {
  const animation = element.animate(keyframes, timing);
  playing.push(animation);
  return new Promise((resolve) => {
    animation.onfinish = animation.oncancel = function () {
      const i = playing.indexOf(animation);
      if (i >= 0) playing.splice(i, 1);
      resolve();
    };
  });
}

// Plays @p transition from the layer @p from to @p to; resolves at its end.
function play(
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
  function move(layer: HTMLElement, keyframes: Keyframe[]) {
    ends.push(animate(layer, keyframes, timing));
  }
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
      screen!.appendChild(from);
      move(from, [{ transform: "none" }, { transform: shift }]);
      break;
    case "wipe":
      move(to, [
        { clipPath: wipes[transition.direction!] || wipes.left },
        { clipPath: "inset(0)" },
      ]);
      break;
    case "split":
      move(to, [{ clipPath: "inset(0 50% 0 50%)" }, { clipPath: "inset(0)" }]);
      break;
    case "zoom":
      move(to, [
        { transform: "scale(0)", opacity: 0 },
        { transform: "none", opacity: 1 },
      ]);
      break;
  }
  return Promise.all(ends);
}

function negate(offset: string): string {
  return offset === "0"
    ? "0"
    : offset.charAt(0) === "-"
      ? offset.slice(1)
      : `-${offset}`;
}

// Ends what the last slide still plays, so a quick step does not wait, and
// leaves only its layer.
function settle() {
  clearTimeout(timer);
  timer = 0;
  if (screen === null) return;
  playing.splice(0).forEach((animation) => {
    animation.finish();
  });
  Array.from(screen.children).forEach((layer) => {
    if (layer !== current) layer.remove();
  });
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
      } catch (e) {}
      return { target, list };
    },
  );
}

// Shows each target as it is once step @p last has played; -1 is before
// the slide's own builds.
function arrange(last: number) {
  builds.forEach((build) => {
    let visible: boolean | null = null;
    build.list.forEach((animation) => {
      if (animation.kind === "emphasis") return;
      if (visible === null) visible = animation.kind !== "entrance";
      if (animation.step <= last) visible = animation.kind === "entrance";
    });
    build.target.style.visibility = visible === false ? "hidden" : "";
  });
}

const opposite: Record<Direction, Direction> = {
  left: "right",
  right: "left",
  up: "down",
  down: "up",
};

// The keyframes that bring a target in by @p effect going @p direction.
function entrance(
  effect: string,
  direction: Direction | undefined,
): Keyframe[] | null {
  const width = shown!.offsetWidth;
  const height = shown!.offsetHeight;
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
      return [{ translate: away[direction!] || away.up }, { translate: "0 0" }];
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
function build(n: number): number {
  let seconds = 0;
  arrange(n);
  if (still()) return seconds;
  builds.forEach((build) => {
    build.list.forEach((animation) => {
      if (animation.step !== n || animation.kind === "emphasis") return;
      const exit = animation.kind === "exit";
      let keyframes = entrance(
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
      if (exit) keyframes.reverse();
      seconds = Math.max(seconds, animation.delay + animation.duration);
      animate(build.target, keyframes, {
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
function show(i: number, forward?: boolean, end?: boolean): Promise<void> {
  settle();
  index = i;
  steps = stepped = 0;
  builds = [];
  const page = pages[i];
  // the view follows, so stopping leaves it at the slide shown last
  if (typeof odr.setPage === "function") odr.setPage(i);
  const token = (showing = {});
  const ready =
    odr.chunks && typeof odr.chunks.load === "function"
      ? odr.chunks.load(page)
      : Promise.resolve();
  return ready
    .catch(() => {})
    .then(() => {
      if (showing !== token || overlay === null) return;
      settle();
      const from = current;
      const to = (current = copy(page));
      shown = to.firstChild as HTMLElement;
      builds = buildsOf(to);
      steps = Number(page.getAttribute("data-odr-steps")) || 0;
      stepped = end ? steps : 0;
      arrange(end ? steps : -1);
      screen!.appendChild(to);
      fit();
      changed();
      const transition = transitionOf(page);
      advance =
        transition !== null && typeof transition.after === "number"
          ? transition.after
          : null;
      const played =
        forward && from !== null && transition !== null && !still()
          ? play(transition, from, to)
          : Promise.resolve();
      return played.then(() => {
        if (showing !== token || overlay === null) return;
        settle();
        arm(end ? 0 : build(0));
      });
    });
}

// A build on or back, else the next or the last slide, which going back
// shows with its builds played.
function step(direction: number): boolean {
  if (overlay === null) return false;
  const to = stepped + direction;
  if (to >= 0 && to <= steps) {
    // A transition finishing now must not replay step 0 over this step.
    showing = {};
    settle();
    stepped = to;
    if (direction > 0) {
      arm(build(to));
    } else arrange(to);
    changed();
    return true;
  }
  const next = reach(index + direction, direction);
  if (next < 0) return false;
  show(next, direction > 0, direction < 0);
  return true;
}

function onKey(event: KeyboardEvent) {
  if (overlay === null || event.altKey || event.ctrlKey || event.metaKey)
    return;
  let handled = true;
  switch (event.key) {
    case "ArrowRight":
    case "ArrowDown":
    case "PageDown":
    case " ":
    case "Enter":
      step(1);
      break;
    case "ArrowLeft":
    case "ArrowUp":
    case "PageUp":
    case "Backspace":
      step(-1);
      break;
    case "Home":
      if (reach(0, 1) >= 0) show(reach(0, 1));
      break;
    case "End":
      if (reach(pages.length - 1, -1) >= 0) show(reach(pages.length - 1, -1));
      break;
    case "Escape":
      odr.presentation!.stop();
      break;
    default:
      handled = false;
  }
  if (handled) swallow(event);
}

// Typing would edit the view behind the show, where its caret still is. A
// composition cannot be stopped, so the editor has to hear of it.
function onInput(event: InputEvent) {
  if (event.cancelable) swallow(event);
}

function swallow(event: Event) {
  event.preventDefault();
  event.stopImmediatePropagation();
}

// A tap on the left third goes back, anywhere else forward; a swipe goes
// the way it is drawn.
let down: { x: number; y: number } | null = null;
function onDown(event: PointerEvent) {
  if (event.button !== 0 || !event.isPrimary) return;
  down = { x: event.clientX, y: event.clientY };
}
function onUp(event: PointerEvent) {
  if (down === null) return;
  const dx = event.clientX - down.x;
  const dy = event.clientY - down.y;
  down = null;
  if (Math.abs(dx) > 40 && Math.abs(dx) > Math.abs(dy)) {
    step(dx < 0 ? 1 : -1);
  } else if (Math.abs(dx) < 10 && Math.abs(dy) < 10) {
    step(event.clientX < window.innerWidth / 3 ? -1 : 1);
  }
}

odr.presentation = {
  // Shows slide @p start, the current page if none, or the next one a show
  // does not skip. False for a view without slides to show.
  start(start) {
    const from =
      typeof start === "number" ? start : odr.getPage ? odr.getPage() : 0;
    let first = reach(from === null ? 0 : from, 1);
    if (first < 0) first = reach(pages.length - 1, -1);
    if (first < 0) return false;
    if (overlay === null) {
      overlay = document.createElement("div");
      overlay.className = "odr-presentation";
      overlay.setAttribute(
        "style",
        "position:fixed;top:0;right:0;bottom:0;left:0;z-index:2147483647;" +
          "overflow:hidden;" +
          "background:#000!important;user-select:none;-webkit-user-select:none;" +
          "touch-action:none",
      );
      screen = document.createElement("div");
      screen.setAttribute(
        "style",
        "position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);" +
          "overflow:hidden",
      );
      overlay.appendChild(screen);
      overlay.addEventListener("pointerdown", onDown);
      overlay.addEventListener("pointerup", onUp);
      document.documentElement.appendChild(overlay);
      overflow = document.documentElement.style.overflow;
      document.documentElement.style.overflow = "hidden";
      document.body.setAttribute("data-odr-presenting", "");
      window.addEventListener("keydown", onKey, true);
      window.addEventListener("beforeinput", onInput, true);
      window.addEventListener("resize", fit);
    }
    show(first);
    return true;
  },
  stop() {
    if (overlay === null) return false;
    settle();
    window.removeEventListener("keydown", onKey, true);
    window.removeEventListener("beforeinput", onInput, true);
    window.removeEventListener("resize", fit);
    overlay.remove();
    overlay = screen = current = shown = showing = null;
    document.documentElement.style.overflow = overflow;
    document.body.removeAttribute("data-odr-presenting");
    // the overlay hid the place from the view, which loses it in a resize
    if (typeof odr.setPage === "function") odr.setPage(index);
    changed();
    return true;
  },
  next() {
    return step(1);
  },
  previous() {
    return step(-1);
  },
  state,
};
