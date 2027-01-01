// What `base.js` offers the other scripts, which bundle none of it.

import type * as lifecycle from "./base/lifecycle.ts";

export type { Context, Feature, Stop } from "./base/lifecycle.ts";

const base = window.odrFrontend!;

export const Installed = base.Installed;
export type Installed = lifecycle.Installed;
export const Part = base.Part;
export type Part<Owner extends Installed> = lifecycle.Part<Owner>;
export const Room = base.Room;
export const define = base.define;
export const claim = base.claim;
