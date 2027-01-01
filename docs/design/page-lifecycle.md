# Page lifecycle

Status: in progress, see [Steps](#steps).

Goal: a document in a DOM is an object that is created and destroyed, and a DOM
holds any number of them. `window.odr` stays, as the shorthand for the document
of a page the renderer wrote.

Related: [editing](editing.md) decision 2 (the host bridge),
[lazy loading](lazy-loading.md), [single-page layout](single-page-layout.md).

## API

```ts
const view: Odr = window.odr.create(root, callbacks); // everything `Odr` offers
view.onEditChange = (detail) => { ... };              // callbacks are its own
view.destroy();
```

- `create` takes the element that holds the markup of one view. It throws on a
  root that is in use, or that is inside or around one.
- `onReady` fires once per document, after `create` returned.
- `destroy` may be called twice, and from inside a callback: what called it goes
  on with a copy of the api of its own, and starts nothing any more. After it the
  document calls no callback, any other call on it throws, and its root can be
  created again. `window.odr` keeps `create`.
- The script of a chunk calls `window.odr.chunks`, which hands it to the
  document that asked for the script, or to none where that was destroyed.
- A page the renderer wrote creates its document on `<body>` by itself, and
  `window.odr` is that document. Hosts change nothing. A host that loads the
  scripts for documents of its own sets `window.odr = {autoStart: false}` ahead
  of them, and `window.odr` then only has `create`. They may then stand in the
  `<head>`.

## Decisions

### 1. A bundle defines a feature; a document installs it

Loading a script has one effect: `define(feature)`. Nothing else at the top
level of a module touches the DOM, adds a listener or holds state.

```ts
define({ name: "search", install(context) { ... } });
```

`install` returns nothing where the markup has no use for the feature, which is
the early return of today's `start()`. `create` installs what is defined, in the
order it was defined. On a page with its own document `define` installs at once,
so an API appears when it does today.

`base.js` has the registry and the classes below, and puts them on `window`
under a name that is no API. Every page loads it ahead of its other scripts.

### 2. A document owns what it starts

`install` gets a `Context`, and registers through it what has to end:

| Member | What |
|---|---|
| `root`, `find`, `findAll` | the element, and lookups inside it only |
| `listen` | a listener, removed on destroy |
| `timeout`, `frame` | a timer or a frame, cancelled on destroy |
| `setStyle`, `setAttribute` | what was there before is put back on destroy |
| `own(cleanup)` | anything else: an observer, an overlay, a connection |
| `dispatch`, `emit` | an event for the other features, a callback of the host |
| `api` | the public object |
| `parts` | what the features share, typed, and not on `api` |

`listen`, `timeout`, `frame` and `own` answer a function that ends it earlier.

`destroy` runs the cleanups last first, each even where another throws. It keeps
a list itself: `AbortSignal` on a listener needs Chrome 90, and the bundles
target Chrome 58 and Safari 11.

### 3. Destroy removes behaviour, not the document

It closes the edit connection, settles open promises, and removes the overlays,
classes and attributes the scripts added. The markup stays as last edited, and
the host removes it. Operations that were not saved are lost, so a host reads
`getOperations()` first.

### 4. State belongs to an instance

A module variable that changes becomes a field of a class, as `SheetView`
already is for a sheet. `install` makes the one of the bundle, an `Installed`,
which makes the others, each a `Part` that reaches them through it.

```ts
class Search extends Installed {
  private hits: Hit[] = [];
}
class Pointer extends Part<PdfAnnotation> {
  // this.context, this.api, this.owner.selection
}
```

- One class for each piece of state with its own rules (a history, a selection,
  a zoom), not one for each bundle.
- What needs the document or another `Part` is a `Part` too, with state or
  without: it reaches them through `context` and `owner`.
- What needs only its arguments is a function.
- Module level keeps constants, those functions, and the wasm module, which is
  loaded once for the window.

### 5. What the window has once is shared by rule

| What | Who gets it |
|---|---|
| Selection, copy, input | the document that holds the selection |
| Keys | the document that holds the focus, else the one last used |
| Scrolling | the scroller of the root; the window for `<body>` |
| Zoom, text size, dark mode | the root |
| URL hash, page height | only the document on `<body>` |
| Host bridge | only the document on `<body>`; others are called directly |
| Printing | the host picks one and states the paper; the rest is hidden |
| Presentation | one at a time; a second one stops the first |

The events between bundles (`odr-page-change`, ...) are dispatched on the root,
and bubble.

### 6. The markup is scoped by a suffix, not a shadow root

Two views collide in one DOM: rules on `body` and `:root`, generated class
names, `@font-face` families, and ids of bookmarks and shared images.

A shadow root would isolate all but the fonts, but Safari before 17 cannot read
a selection inside one, which editing, copying and marking need.

- Every rule, shipped or generated, starts at `.odr-document`, the class of a
  document's root. The renderer writes it on `<body>`, and `create` on a root
  without it. `<html>` has `.odr-root`, for the colour scheme of the canvas and
  the overscroll. The variables (`--odr-*`) are the root's too, so a host that
  overrides one on `:root` has to name `.odr-document` instead. The class names a
  pdf page repeats by the thousand (`.t`, `.p`, ...) stay bare.
- `HtmlConfig::name_suffix` ends the names the renderer makes up: classes, ids
  and pdf fonts. Empty by default. The ids of bookmarks need none, as a link is
  followed inside its document. A font a file embeds keeps its name, which
  editing reads back, so of two files that embed the same family one font wins.
- `HtmlConfig::fragment` writes a view without `<html>` and `<head>`: a
  `.odr-fragment` with the styles and the root, for a host to put into its page.
  It has no script, as one in `innerHTML` does not run; the host loads those its
  resources name. Its rules name `.odr-document<suffix>`, so a dark view stands
  beside a light one, and the bare classes of a pdf page get that prefix too:
  `.t` of one file would else outrank the generated classes of an earlier one.
  The root states the text styles it would inherit from the host.
- The scripts and fonts a fragment loads later have the same names for every file
  of a kind, so `HtmlConfig::resource_locator` says where each is.

Frames stay the recommendation for a file that is not trusted.

## Steps

Each is a pull request that leaves pages working.

1. (done) `define`, `Context`, `create` and `destroy`, with `search`, `fonts`
   and `text-scale` on them.
2. (done) The other bundles: `viewport`, `document-view`, `pagination`,
   `spreadsheet`, `editing`, `sheet-editor`, `document-editor`,
   `pdf-annotation`, `text`, `read-aloud`, `presentation` and `host-bridge`. The
   internals left `window.odr` for `parts`, but for the three of step 6.
3. (done) `create` and `destroy` in `page-api.d.ts`, for one document at a time.
4. (done) The name suffix, and the scoped styles, which change the reference
   output.
5. (done) Two documents in one DOM: what the window has once is shared, a
   document scrolls in the part of the page it is in, and `fragment` renders a
   view to put there.
6. (done) The internals the tests of the apps call went off `window.odr`:
   `goToCell` stands in for `sheet.pin`, a double click on the cell for
   `editing.editAt`, and `loadFormulas`, a promise, for `editing.hasModule`.
   Nothing stands in for `sheet.pin(null)`.

## Checks

- For each converted bundle, a browser check creates and destroys a document and
  finds no listener, observer, timer or added node left; a second `create` on
  the same root works.
- Two documents of each kind side by side: an edit, a search, an
  undo and a zoom in one leave the other as it was.
