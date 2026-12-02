# Edit corpus

Real gestures in a browser, replayed through core. Each case of
[`cases.py`](cases.py) is a small document and the steps a reader takes in
it: a caret or selection, keys, text, an IME composition, a toolbar call.

```bash
cd test/browser/corpus
PYTHONPATH=<build>/python python make.py   # renders out/<case>.html
./serve                                        # serves on :8737
PLAYWRIGHT_MODULE=<playwright-core> node record.cjs   # writes recorded.json
PYTHONPATH=<build>/python python replay.py
```

`record.cjs` plays each case in Chromium with real key events and CDP IME
events, on a page connected to a host that acknowledges every transaction.
It records the save envelope (`getOperations`), the transactions and what the
page shows: per paragraph, its addressed runs, joined where they look alike,
with bold, italic and link.

`replay.py` applies the envelope through `Document.edit` and, on a second
fresh document, the transactions through an edit session. Both must show what
the page showed, also after a save and a reopen.

`recorded.json` is checked in, so `python/tests/test_edit_corpus.py` replays
it in CI without a browser. Record again after a change to what the page
sends, and add a case for every shape a fix touched.
