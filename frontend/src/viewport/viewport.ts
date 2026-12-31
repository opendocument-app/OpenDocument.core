// The viewport of a view: its zoom, its chunks, its pages and the place the
// reader is at in it.

import { Installed } from "../lifecycle.ts";
import { Activity } from "./activity.ts";
import { Zoom } from "./zoom.ts";
import { ColorScheme } from "./color-scheme.ts";
import { ChunkCalls } from "./chunk-calls.ts";
import { Print } from "./print.ts";
import { Position } from "./position.ts";
import { Capabilities } from "./capabilities.ts";
import { Chunks } from "./chunks.ts";
import { Hold } from "./hold.ts";
import { Links } from "./links.ts";
import { Pages } from "./pages.ts";
import { Seeker } from "./seek.ts";
import { TextClips } from "./text-clips.ts";
import { Turns } from "./turns.ts";
import { Fit } from "./fit.ts";
import { Boxes } from "./boxes.ts";
import { ChunkTexts } from "./chunk-text.ts";
import { Leaves } from "./leaves.ts";

export class Viewport extends Installed {
  readonly body = this.context.root;

  readonly paginationRoot = this.context.find<HTMLElement>(
    "[data-odr-pagination]",
  );

  // The pages of a paged view (`single-page-layout.md`). The current one is
  // kept as the element, so an insert or a removal before it keeps it.
  readonly single = this.body.getAttribute("data-odr-page-layout") === "single";
  readonly pageList = this.body.getElementsByClassName("odr-page");

  // An image view, whose picture stands in the middle as a page alone does.
  readonly picture = this.body.classList.contains("odr-picture");
  readonly activity = new Activity(this);
  readonly zoom = new Zoom(this);
  readonly colorScheme = new ColorScheme(this);
  readonly chunkCalls = new ChunkCalls(this);
  readonly print = new Print(this);
  readonly position = new Position(this);
  readonly capabilities = new Capabilities(this);
  readonly chunks = new Chunks(this);
  readonly hold = new Hold(this);
  readonly links = new Links(this);
  readonly pages = new Pages(this);
  readonly seeker = new Seeker(this);
  readonly textClips = new TextClips(this);
  readonly turns = new Turns(this);
  readonly fit = new Fit(this);
  readonly boxes = new Boxes(this);
  readonly texts = new ChunkTexts(this);
  readonly leaves = new Leaves(this);

  /// The hash of the URL, which speaks to the document of the whole page only.
  hash(): string {
    return this.context.whole ? window.location.hash : "";
  }

  start() {
    this.activity.start();
    this.zoom.start();
    this.colorScheme.start();
    this.chunkCalls.start();
    this.print.start();
    this.position.start();
    this.capabilities.start();
    this.seeker.start();
    this.turns.start();
    this.boxes.start();
    this.links.start();

    this.pages.startPageHeight();
    this.pages.openPage();
    this.hold.startHold();
    this.seeker.startInterrupts();
    this.chunks.startChunks();
    this.textClips.startTextClips();
    this.turns.startTurns();
    this.seeker.startSeeking();
    this.links.startLinks();
    this.turns.askForHashedPage();
    this.capabilities.startReady();
  }
}
