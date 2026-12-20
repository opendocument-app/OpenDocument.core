# docs.opendocument.app

The documentation site: [Starlight](https://starlight.astro.build/) for the
pages, and one generator per language for the API reference.

```sh
npm ci
npm run build      # everything, into dist/; also checks every link
npm run dev        # the pages, with the API reference last built
```

`npm run api` writes the references. `api:java` needs a JDK 25 or newer, from
`JAVA_HOME` or the `PATH`. The pages of older ones cover the header of the site.
`api:cpp` needs [doxygen](https://www.doxygen.nl/) 1.11 or newer on the `PATH`.
Older ones report references that are fine.
`api:python` needs Doxygen too, and a Python (`PYTHON`, else `python3`) with
`pip install -r requirements.txt pyodr`. `api:swift` needs Xcode, and is skipped
off macOS.

| Path | What |
|---|---|
| `src/content/docs/` | The pages written for the site. |
| `scripts/sync.mjs` | Writes the pages whose text lives elsewhere: the binding READMEs, the format table of the main README, `docs/design` and the changelog. Edit the source, not the copy. |
| `doxygen/` | The C++ reference, written to `public/cpp`. |
| `scripts/api-java.mjs` | The Java reference, by javadoc, written to `public/java`. It serves Android too, which has the same classes. |
| `scripts/api_python.py` | The Python reference, written to `public/python`: the signatures of the installed `pyodr`, with the C++ comment wherever the bindings have no docstring. |
| `scripts/api-swift.mjs` | The Swift reference, by DocC, written to `public/swift`. It reads the headers and Swift sources under `apple/`, so it needs no built framework. |
| `typedoc.json` | The JavaScript reference, from `wasm/js/index.d.ts`, written to `public/js`. |
| `src/references.mjs` | The header that every page of the references gets in `dist/`. `npm run dev` shows them without it. `public/reference.css` gives them the colors of the site. |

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
