// Stands in for `base.js`. Comes ahead of a module with a class of its own.

import { Installed, Part } from "../src/base/lifecycle.ts";
import { Room } from "../src/base/port.ts";

Object.assign(globalThis, {
  window: { odrFrontend: { Installed, Part, Room } },
});
