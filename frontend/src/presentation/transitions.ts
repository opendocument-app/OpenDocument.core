// What a slide states of its motion, and the keyframes that play it.

export type Direction = "left" | "right" | "up" | "down";

/// `data-odr-transition` of a slide: how it comes in, in seconds, and after
/// how many the next one follows.
export interface Transition {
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

export interface Build {
  target: HTMLElement;
  list: BuildEffect[];
}

export function transitionOf(page: Element): Transition | null {
  try {
    return JSON.parse(page.getAttribute("data-odr-transition") ?? "null");
  } catch {
    return null;
  }
}

export function buildsOf(layer: Element): Build[] {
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

const opposite: Record<Direction, Direction> = {
  left: "right",
  right: "left",
  up: "down",
  down: "up",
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

/// How the slide @p to comes in over @p from, each left out where it stays.
interface Moves {
  to?: Keyframe[];
  from?: Keyframe[];
}

/// The moves of @p transition onto the slide in @p layer.
export function movesOf(transition: Transition, layer: HTMLElement): Moves {
  const offset = offsets[transition.direction!] || offsets.left;
  const shift = {
    transform: `translate(${offset[0]},${offset[1]})`,
  };
  const back = {
    transform: `translate(${negate(offset[0])},${negate(offset[1])})`,
  };
  const none = { transform: "none" };
  switch (transition.effect) {
    case "fade":
      return { to: [{ opacity: 0 }, { opacity: 1 }] };
    case "push":
      return { to: [back, none], from: [none, shift] };
    case "cover":
      return { to: [back, none] };
    case "uncover":
      return { from: [none, shift] };
    case "wipe":
      return {
        to: [
          { clipPath: wipes[transition.direction!] || wipes.left },
          { clipPath: "inset(0)" },
        ],
      };
    case "split":
      return {
        to: [{ clipPath: "inset(0 50% 0 50%)" }, { clipPath: "inset(0)" }],
      };
    case "zoom":
      return {
        to: [
          { transform: "scale(0)", opacity: 0 },
          { transform: "none", opacity: 1 },
        ],
      };
    case "box":
    case "diamond":
    case "circle": {
      const closed = { clipPath: irises[transition.effect][0] };
      const open = { clipPath: irises[transition.effect][1] };
      return transition.reverse
        ? { from: [open, closed] }
        : { to: [closed, open] };
    }
    case "wheel":
    case "wedge":
      return {
        to: turning(
          layer,
          transition.blades || 1,
          transition.effect === "wedge",
          transition.reverse === true,
        ),
      };
  }
  return {};
}

/// The keyframes of @p effect on a target of @p slide, null for no motion.
function entrance(
  effect: string,
  direction: Direction | undefined,
  slide: HTMLElement,
): Keyframe[] | null {
  const width = slide.offsetWidth;
  const height = slide.offsetHeight;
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

/// The keyframes that play @p build on @p slide.
export function buildFrames(build: BuildEffect, slide: HTMLElement) {
  const exit = build.kind === "exit";
  const keyframes = entrance(
    build.effect,
    exit ? opposite[build.direction!] : build.direction,
    slide,
  )?.map((keyframe) => ({ ...keyframe, visibility: "visible" })) ?? [
    { visibility: "hidden" },
    { visibility: "visible" },
  ];
  return exit ? keyframes.reverse() : keyframes;
}
