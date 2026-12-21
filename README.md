# OpenDocument.core

[![Build](https://github.com/opendocument-app/OpenDocument.core/actions/workflows/build_test.yml/badge.svg)](https://github.com/opendocument-app/OpenDocument.core/actions/workflows/build_test.yml)
[![Release](https://img.shields.io/github/v/release/opendocument-app/OpenDocument.core)](https://github.com/opendocument-app/OpenDocument.core/releases)
[![PyPI](https://img.shields.io/pypi/v/pyodr.svg)](https://pypi.org/project/pyodr/)
[![npm](https://img.shields.io/npm/v/@opendocument/odr-core.svg)](https://www.npmjs.com/package/@opendocument/odr-core)
[![Maven Central](https://img.shields.io/maven-central/v/app.opendocument/odr-core-android.svg)](https://central.sonatype.com/artifact/app.opendocument/odr-core-android)
[![License: MPL 2.0](https://img.shields.io/badge/License-MPL_2.0-brightgreen.svg)](LICENSE)

A C++ library that reads documents and renders them to HTML, and edits and
saves the office formats. It is the engine behind
[OpenDocument Reader](https://opendocument.app/) on
[Android](https://github.com/opendocument-app/OpenDocument.droid) and
[iOS](https://github.com/opendocument-app/OpenDocument.ios).

```cpp
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <iostream>

const odr::DecodedFile file = odr::open("/path/to/document.odt");
const odr::HtmlService service = odr::html::translate(file, odr::HtmlConfig());
const odr::Html html = service.bring_offline("output-dir");
for (const odr::HtmlPage &page : html.pages()) {
  std::cout << page.name << ": " << page.path << '\n';
}
```

An editable page records the user's edits as an op log, and
`Document::edit` replays it onto the file before a save. See the
[editing design](docs/design/editing.md).

## Formats

Read: the library renders it to HTML. Edit: an editable page records the
user's edits, and the file saves them back.

| Format | Read | Edit | Notes |
|---|:-:|:-:|---|
| OpenDocument | yes | yes | odt, ods, odp, odg, and the flat xml forms fodt, fods, fodp, fodg. Encrypted files are decrypted. |
| Office | yes | yes | docx, xlsx, pptx (Office Open XML). Encrypted files are decrypted. |
| Office binary | yes | no | doc, xls, ppt (Office 97 to 2003). Text and direct formatting; ppt also JPEG and PNG pictures. Encrypted files are decrypted. |
| PDF | yes | annotate | Own parser. Encrypted files are decrypted. Annotations, and pages removed, moved, turned and added. |
| iWork | yes | no | pages, numbers, key. Text and tables. No styles, images, masters, presenter notes, number formats or merged cells. Password-protected files are decrypted. |
| Markdown | yes | yes | md, markdown. CommonMark plus the GitHub extensions. Raw html and rules are dropped; an image shows its alt text. Chosen by the file name, as it has no signature; unnamed bytes need `FileType::markdown`. |
| RTF | yes | no | Body text only. |
| Plain text | yes | yes | txt |
| CSV | yes | yes | Cell values only. Saves as UTF-8. |
| JSON, XML | yes | no | |
| Archives | yes | no | zip, cfb, rar, tar, gz: a listing. RAR 4 and 5: encrypted entries are listed but not read. A gz of a tar lists the tar, of anything else the one file. |
| Images | yes | no | png, gif, jpeg, bmp, webp, tiff, heif, avif, jxl, ico, svg, svm. |
| Other images | detected | no | jp2, psd, wmf, emf: opened, not rendered, as no browser shows them. |
| Fonts | yes | no | ttf, otf: a specimen page. |
| Audio, video | plays | no | mp3, m4a, ogg, wav, flac, mp4, mov, 3gp, mkv, avi. Detected by content; the browser plays the original bytes in an html media page. |

Recognised but not decoded: wpd (by content), xlsb and html (by name). A
caller can name them, but opening one throws. Saving with a password is
supported for odt, ods, odp, odg, docx, xlsx and pptx.

`odr::text::translate` (`<odr/text.hpp>`) writes the text of a document, a
pdf or a text file in reading order, for speech or search, without the HTML.

The pages of the types with `FileTypeCapabilities::translate_text` can be read
aloud: the page picks the text, and the host's voice speaks it. See
[read-aloud](docs/design/read-aloud.md).

`capabilities_by_file_type(FileType)` says per format whether the library can
detect, open, decrypt, render, write as text, edit, save or encrypt it. It is a
declared upper bound. `DecodedFile::capabilities()` and
`Document::is_editable` answer for a concrete file. `file_extensions_by_file_type` and `mimetypes_by_file_type` list
every accepted extension and MIME type, including aliases such as `docm`,
`dotx`, `xltx` and `ppsx`.

## Bindings

| Platform | Package | Docs |
|---|---|---|
| Python | [`pyodr`](https://pypi.org/project/pyodr/) | [python](python/README.md) |
| Java, Android | [`app.opendocument:odr-core-android`](https://central.sonatype.com/artifact/app.opendocument/odr-core-android) | [jni](jni/README.md), [android](android/README.md) |
| Swift (Apple) | `OdrCore`, a Swift package | [apple](apple/README.md) |
| JavaScript (WebAssembly) | [`@opendocument/odr-core`](https://www.npmjs.com/package/@opendocument/odr-core) | [wasm](wasm/README.md) |
| C++ | `odrcore`, a Conan recipe | [Build](#build) |

## Build

The build requires CMake 3.20 or newer, Conan 2 and a C++23 compiler. Public
headers support C++20 consumers. See [`AGENTS.md`](AGENTS.md) for the build and
test loop and the coding conventions.

To use the library from another Conan project, export the recipe:

```bash
conan export . --name odrcore --version VERSION
```

## Tests

After a test run, check that every embedded font survives
[OTS](https://github.com/khaledhosny/ots). A rejected font renders as tofu.

```bash
pip install opentype-sanitizer
python test/scripts/check_fonts.py cmake-build-relwithdebinfo/test/output
```

Check that the text layer of each pdf page holds the words that
[Ghostscript](https://www.ghostscript.com) reads from the source pdf. A file
fails below its floor in `test/scripts/pdf_text_floors.json`.

```bash
brew install ghostscript
python test/scripts/check_pdf_text.py test/data/input cmake-build-relwithdebinfo/test/output
```

`SaveCorpus` edits a few words in every editable corpus document, saves it,
and keeps the file under `test/output/saved` of the build directory. Our own reader accepts
packages that LibreOffice refuses, so load the saved files in LibreOffice
before a change to a save path lands.

```bash
python test/scripts/check_saved_files.py cmake-build-relwithdebinfo/test/output/saved
```

To compare the rendered output against the reference output in a browser, run
the [compare-html](https://github.com/opendocument-app/compare-html) server:

```bash
./test/scripts/compare_output_server.sh
```

## Documentation

- [docs.opendocument.app](https://docs.opendocument.app/): guides, the API reference and the design docs
- [`AGENTS.md`](AGENTS.md): architecture, directory map, conventions, releasing
- [`docs/design/`](docs/design/README.md): design decisions
- [`tools/pdf`](tools/pdf/README.md): generators for the PDF encoding data
- [`CHANGELOG.md`](CHANGELOG.md) and the [releases](https://github.com/opendocument-app/OpenDocument.core/releases)

## License

[Mozilla Public License 2.0](LICENSE). The PDF font and encoding tables in
`src/odr/internal/pdf/` come from third-party data. See
[`tools/pdf/THIRD_PARTY_LICENSES.md`](tools/pdf/THIRD_PARTY_LICENSES.md).
