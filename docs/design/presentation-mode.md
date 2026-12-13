# Presentation mode design

Status: built.

Related: [`single-page-layout.md`](single-page-layout.md) shows one page at a
time and names the current one; presentation mode builds on its page list.

## Problem

A rendered presentation can be read and edited, but not shown. A host that
wants to present has to hide the page chrome, fit one slide to the screen,
step through it, and play what the author animated. Every host would build
this again, and none can play the animations, which the view does not state.

## Decisions

### 1. The page presents; the host owns the screen

`presentation.js` adds a mode to any view of slides:

| Call | What it does |
|------|--------------|
| `odr.presentation.start(index)` | shows slide `index` (default: the current page) alone, fitted to the window, its builds not yet played |
| `odr.presentation.stop()` | back to the view, at the slide shown last |
| `odr.presentation.next()` / `previous()` | the next build or slide; false at either end |
| `odr.presentation.state()` | `{running, slide, step, steps}`, or null outside the mode |
| `odr.onPresentationChange(state)` | after any of the above, also from a key or a tap |

- **Fullscreen is the host's.** A browser asks for it on a gesture, and an
  app has its own way to hide its bars. The page fits the slide to whatever
  window it is given, centred on black.
- **Keys and touch.** Right, Down, Space, Enter, PageDown, a click or a tap
  on the right two thirds go forward; Left, Up, Backspace, PageUp and a tap
  on the left third go back; Home and End jump; Escape stops. A swipe goes
  either way. `host-bridge.js` forwards `presentationChange` as it does
  every `odr.on*`.
- **The view is left alone.** The shown slide is a copy, in an overlay on
  `<html>` outside the body and its zoom, without the view's page class or
  its edit markup. The view's editing, selection and zoom stay as they are;
  it only turns to the shown slide (`odr.setPage`), which also loads the
  slide's chunk before it is copied. `<body>` carries `data-odr-presenting`
  while a show runs.
- **Hidden slides are skipped**, as a slide show skips them. The view marks
  them `data-odr-hidden`.

### 2. Core states transitions and builds; the page plays them

The formats say the same thing in two vocabularies: pptx in `p:transition`
and the `p:timing` tree, odp in the drawing page style
(`smil:type`, `presentation:transition-speed`, `presentation:duration`) and
the `anim:par` tree. Core reads both into one public model:

```cpp
struct SlideTransition {
  SlideTransitionEffect effect; // cut, fade, push, wipe, cover, uncover, split, zoom
  std::optional<MotionDirection> direction; // where the motion goes
  double duration;             // seconds
  std::optional<double> advance_after; // seconds; none advances on a click
};

struct SlideAnimation {
  Element target;              // a frame, or a paragraph of one
  std::uint32_t step;          // 0 plays with the slide, 1 on the first click, ...
  AnimationKind kind;          // entrance, exit, emphasis
  AnimationEffect effect;      // appear, fade, fly, wipe, split, zoom
  std::optional<MotionDirection> direction;
  double delay;                // seconds after its step starts
  double duration;
};

std::optional<SlideTransition> Slide::transition() const;
std::vector<SlideAnimation> Slide::animations() const;
```

- **Steps and delays are resolved in core.** A "with previous" effect shares
  its step; an "after previous" one shares it with a delay that adds the
  durations before it. Both PowerPoint and LibreOffice write that sum as the
  begin of a sub-group, so the reader adds the sub-group's begin to the
  effect's own. A click group is a step; a group that starts with the slide
  is step 0. The page needs no timing tree.
- **A target is a frame or a paragraph.** pptx names the shape by its
  `p:cNvPr` id and a paragraph by `p:pRg`; odp names either by `xml:id` or
  `draw:id`. A build whose target cannot be found is dropped.
- **What a browser cannot play is shown.** Motion paths, colour emphasis and
  the rarer effects read as `appear` (entrance, exit) or nothing (emphasis),
  so the slide still ends up as the author left it.
- **The view writes it as data:** the slide gets `data-odr-transition` and
  `data-odr-steps`, and each target `data-odr-animation`, a JSON list of
  `{step, kind, effect, direction, delay, duration}`. Outside presentation
  mode they do nothing, so every slide reads complete.

### 3. CSS does the motion

Each effect is a Web Animations keyframe list on the target (opacity,
transform, clip-path), and a transition is one on the outgoing and incoming
slide. Going back jumps to the state before the step, unanimated, as slide
shows do.

- **A transition plays going on**, onto the slide that states it, and not
  on the first slide a show starts at.
- **A step during a transition ends it** and goes on at once, so a quick
  presenter never waits on motion.
- **`advance_after` counts from the end of the transition.** A step by hand
  in the meantime cancels it.
- **`prefers-reduced-motion` cuts.** The slides and builds still change,
  without motion.
- **A build moves with `translate`, `scale`, `opacity` and `clip-path`**,
  never `transform`, so a rotated frame keeps its rotation. A fly starts or
  ends a slide's width or height away, outside the clipped screen. An
  entrance is hidden from the slide's start until its step, and while its
  delay runs; an exit is shown until it has played.
- **`advance_after` goes on to the next build** where one is left, as a
  click would.
- **The duration is the file's.** pptx states `spd` (slow 1 s, medium
  0.75 s, fast 0.5 s, as PowerPoint plays them) and, since 2010, `p14:dur`
  in `mc:AlternateContent`. odp states the speed on the style and the exact
  time on the page's `anim:transitionFilter`.
- **The direction is where the motion goes.** pptx `dir` says so already;
  an odp `smil:subtype` names where it comes from, so the reader turns it
  round, and `smil:direction="reverse"` turns it back. A reversed
  `slideWipe` is an uncover.

## Steps

1. `odr.presentation` over the page list: fit, keys, touch, hidden slides.
2. Transitions: model, pptx and odp readers, the page playing them.
3. Builds: model, pptx and odp readers, the page stepping them.
