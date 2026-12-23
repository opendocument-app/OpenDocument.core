// The viewport of a view: its zoom, its chunks, its pages and the place the
// reader is at in it.

import "./zoom.ts";
import "./color-scheme.ts";
import "./chunk-calls.ts";
import "./print.ts";
import "./position.ts";
import { startReady } from "./capabilities.ts";
import { startChunks } from "./chunks.ts";
import { startHold } from "./hold.ts";
import { startLinks } from "./links.ts";
import { openPage, startPageHeight } from "./pages.ts";
import { startInterrupts, startSeeking } from "./seek.ts";
import { startTextClips } from "./text-clips.ts";
import { askForHashedPage, startTurns } from "./turns.ts";

startPageHeight();
openPage();
startHold();
startInterrupts();
startChunks();
startTextClips();
startTurns();
startSeeking();
startLinks();
askForHashedPage();
startReady();
