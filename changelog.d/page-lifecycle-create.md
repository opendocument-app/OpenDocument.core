### Host page API

- A page can create and destroy its document. `odr.destroy()` ends the one of a
  rendered page: its listeners, timers and overlays go, and the markup stays. A
  host that sets `window.odr = {autoStart: false}` ahead of the scripts creates
  it with `odr.create(root, callbacks)` on an element of its choice, one at a
  time.
