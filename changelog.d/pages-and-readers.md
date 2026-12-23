### PDF

- A page can be turned before it has loaded, and one that loads late keeps its
  size as it is turned.
- A turned page and an added blank one print on a sheet of their own shape.
- Under a single-page layout, marks on a page not shown stay, and a stroke
  begins under the pen in WebKit.
- A selection over text of mixed sizes makes one box per line.
- `odr.annotation` throws on an unknown tool, and on a colour or a width that
  is no number, which made a save fail.

### Host page API

- A search finds no hit inside a Hangul syllable or a voiced kana, and takes a
  line break as a space.
- Read-aloud no longer repeats the end of a paragraph that a search has marked.
- `setZoom(null)` and `setTextScale(null)` change nothing.
