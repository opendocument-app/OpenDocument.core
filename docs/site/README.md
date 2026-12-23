# docs.opendocument.app

The documentation site, on [Starlight](https://starlight.astro.build/). The API
references are pages of it like any other: a script per language reads the API
into one JSON model, and one script writes the pages of all of them.

```sh
npm ci
npm run build      # everything, into dist/; also checks every link
npm run dev        # the pages, with the API reference last built
```

`npm run api` writes the references.

- `api:cpp` needs [doxygen](https://www.doxygen.nl/) 1.11 or newer on the
  `PATH`. Older ones report references that are fine.
- `api:java` needs a JDK 21 or newer, from `JAVA_HOME` or the `PATH`.
- `api:python` needs doxygen too, and a Python (`PYTHON`, else `python3`) with
  `pip install -r requirements.txt pyodr`.
- `api:swift` needs Xcode, and is skipped off macOS.
- `api:pages` turns what they left in `.api` into pages. Run it alone after a
  change of the layout.

| Path | What |
|---|---|
| `src/content/docs/` | The pages written for the site. |
| `scripts/sync.mjs` | Writes the pages whose text lives elsewhere: the binding READMEs, the format table of the main README, `docs/design` and the changelog. Edit the source, not the copy. |
| `src/components/` | The drawings and interactive parts, as inline vector graphics in the colors of the site. What "How it works" says of the sample files is what the library answers for those of opendocument.app. |
| `scripts/api_cpp.py` | The C++ API, from the XML of doxygen. `doxygen_xml.py` holds what the Python script shares. |
| `scripts/api-java.mjs` | The Java API, through `ApiDoclet.java`. It serves Android too, which has the same classes. |
| `scripts/api_python.py` | The Python API: the signatures of the installed `pyodr`, with the C++ comment wherever the bindings have no docstring. |
| `scripts/api-swift.mjs` | The Swift API, from symbol graphs of the headers and Swift sources under `apple/`, so it needs no built framework. |
| `scripts/api-js.mjs` | The JavaScript API, from what TypeDoc reads in `wasm/js/index.d.ts`, and what a rendered page offers on `window.odr`, from `src/odr/internal/html/frontend/page-api.d.ts`. `npm run check:page` holds the latter against the scripts. |
| `scripts/api-pages.mjs` | The pages of all of them. It describes the model. A name in backticks links itself. |
| `scripts/api-groups.mjs` | The groups of the sidebar. A new type that C++ has no namesake for may need an entry; the script says so. |
| `src/references.mjs` | The languages, the sidebar of their references, and the links from names in the guides to the C++ reference. `src/sidebar.ts` opens the one the reader is in. |

The build fails on a broken link and on a reference in a doc comment that names
nothing. It does not ask for a comment on every symbol.

## Deployment

`.github/workflows/docs.yml` builds the site for every push and deploys it to
GitHub Pages when the newest release is published. To deploy a fix of the text
before the next release, dispatch the workflow against main.

The repository needs these settings once:

- Pages: GitHub Actions as the source, `docs.opendocument.app` as the domain.
- Environments, `github-pages`: a deployment rule for tags `v*` beside the one
  for `main`. Without it a release is not allowed to deploy.
- DNS: a CNAME of `docs` to `opendocument-app.github.io`.
