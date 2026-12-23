// How long a call that waits for the page may take.

import type { TimeoutOptions } from "../../page-api";

export const defaultTimeout = 30000;

export function timeLimit(options?: TimeoutOptions | null): number {
  const limit = options && options.timeout;
  // a longer delay than a timer takes would end at once
  return typeof limit === "number" && limit >= 0
    ? Math.min(limit, 0x7fffffff)
    : defaultTimeout;
}
