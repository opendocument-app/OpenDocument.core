// Text clips in a browser that draws them before their font is there.

// Chromium 91 keeps what a text clip drew before its font arrived, which is
// nothing. Only a change inside the clip makes it draw again.
function redrawTextClips() {
  const clips = document.querySelectorAll("clipPath");
  for (let i = 0; i < clips.length; ++i) {
    const last = clips[i].lastElementChild;
    if (last !== null && last.localName === "text") {
      clips[i].appendChild(last);
    }
  }
}

export function startTextClips() {
  if (document.fonts && document.fonts.addEventListener) {
    document.fonts.ready.then(redrawTextClips);
    // a page that loads later brings fonts of its own
    document.fonts.addEventListener("loadingdone", redrawTextClips);
  }
}
