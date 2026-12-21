# Presentation mode

Status: built.

Related: [`single-page-layout.md`](single-page-layout.md), whose page list
presentation mode steps through.

## Problem

A rendered presentation can be read and edited but not shown. Every host
would have to hide the chrome, fit a slide, step through it and play the
animations, which the view did not state.

## Decisions

### 1. The page presents; the host owns the screen

`presentation.js` adds `odr.presentation` (`start`, `stop`, `next`,
`previous`, `state`) and `odr.onPresentationChange`, forwarded as
`presentationChange`.

- **Fullscreen is the host's.** A browser grants it only on a gesture, and
  an app hides its bars its own way. The page fits the slide to whatever
  window it gets, centred on black.
- **Keys and touch** as a slide show: forward and back keys, taps on the
  right two thirds and left third, swipes, Home/End, Escape.
- **The view is left alone.** The shown slide is a copy in an overlay on
  `<html>`, outside the body's zoom and without edit markup. The view only
  turns to the slide (`odr.setPage`), which also loads its chunk.
- **Hidden slides** (`data-odr-hidden`) are skipped.

### 2. Core states transitions and builds; the page plays them

pptx (`p:transition`, `p:timing`) and odp (drawing-page style,
`anim:par`) say the same thing in two vocabularies. Core reads both into one
public model, `Slide::transition()` and `Slide::animations()`
(`SlideTransition`, `SlideAnimation` in `odr/document_element.hpp`).

- **Steps and delays are resolved in core**, so the page needs no timing
  tree. "With previous" shares a step; "after previous" shares it with a
  delay summing the durations before. Both PowerPoint and LibreOffice write
  that sum as a sub-group's begin, which the reader adds to the effect's.
- **A target is a frame or a paragraph** (pptx `p:cNvPr` id and `p:pRg`;
  odp `xml:id` or `draw:id`). A build whose target is missing is dropped.
- **What a browser cannot play is shown**: motion paths, colour emphasis and
  rarer effects become `appear` (entrance, exit) or nothing (emphasis), so
  the slide ends as the author left it.
- **The view writes it as data**: `data-odr-transition` and
  `data-odr-steps` on the slide, `data-odr-animation` on each target.
  Outside presentation mode they do nothing, so every slide reads complete.
- **Durations are the file's**: pptx `spd` as PowerPoint plays it (slow 1 s,
  medium 0.75 s, fast 0.5 s) unless `p14:dur` states it; odp's exact time
  is on `anim:transitionFilter`.
- **A direction is where the motion goes.** pptx `dir` says so; an odp
  `smil:subtype` names where it comes from, so it is reversed, and
  `smil:direction="reverse"` reverses it back. A reversed `slideWipe` is an
  uncover.

### 3. Web Animations do the motion

- Going back jumps to the state before the step, unanimated.
- A transition plays onto the slide that states it, not onto the first
  slide of a show.
- A step during a transition ends it, so a presenter never waits on motion.
- `advance_after` counts from the end of the transition and goes on to the
  next build where one is left; a manual step cancels it.
- `prefers-reduced-motion` cuts.
- Builds animate `translate`, `scale`, `opacity` and `clip-path`, never
  `transform`, so a rotated frame keeps its rotation.
