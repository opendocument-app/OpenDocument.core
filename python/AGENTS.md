# AGENTS.md — python bindings

pybind11 bindings for the public C++ API (`src/odr/*.hpp`), packaged as
`pyodr`. `src/` has one `bind_*` unit per public-API area, `pyodr/` the
pure-python package (`cli.py` is the `pyodr` console script), `tests/` the
pytest suite. Build and test loop: [`README.md`](README.md).

## Rules

- Bind the public API only. Never include `odr/internal/...` headers.
- Mirror the C++ names. A `Logger` parameter is an optional trailing `logger`
  argument that defaults to `Logger.null()`.
- `ILogger` is bound with the trampoline `PyLogger` in `bind_logger.cpp`, so a
  Python class can implement a sink. Two rules there matter only at teardown,
  so a passing happy-path test proves nothing:
  - `adopt_sink` hands the sink to C++ as a `shared_ptr` that owns a
    reference to the Python object. Otherwise `Logger(MySink())` leaves C++
    with a dead object.
  - `flush()` dispatches through `py::get_override`, not
    `PYBIND11_OVERRIDE_PURE`. Sinks flush from destructors, and a "pure
    virtual not implemented" exception there aborts the process.
- `LogLevel` is bound with `py::arithmetic()`, so `level >= LogLevel.warning`
  works inside `will_log`.
- Anything that returns an `Element` (or a subtype or iterator) carries
  `keep_self_alive` (`py::keep_alive<0, 1>()`), so a handle keeps its
  `Document` alive. The pdf handles hold their parse themselves and need none.
- Stream-based C++ APIs (`write`, `save`, `pipe`) return `bytes` or `str`.
- New public C++ API: extend the matching `bind_*.cpp` and add a pytest.
- Python is formatted with `black`, and CI (`.github/workflows/python.yml`)
  checks it.
- Tests stay hermetic. `tests/conftest.py` builds every input inline. The one
  exception is `test_edit_corpus.py`, which replays the checked-in
  `test/browser/corpus/recorded.json`. Tests that need the HTTP server skip on
  `pyodr.has_http_server`.
