// Running a script that fills chunks, which core writes (`lazy-loading.md`).

import { claim } from "../lifecycle.ts";
import type { Context } from "../lifecycle.ts";

/// Calls @p done once, with false where the script failed or the document was
/// destroyed ahead of it.
export function runChunkScript(
  context: Context,
  source: string,
  done: (ran: boolean) => void,
) {
  const script = document.createElement("script");
  let ran = false;
  claim(script, context);
  script.src = source;
  document.head.appendChild(script);
  const stop = context.own(() => {
    script.remove();
    done(ran);
  });
  script.onload = () => {
    ran = true;
    stop();
  };
  script.onerror = stop;
}
