# CSV plan

Open work only. The module's rules are in [`AGENTS.md`](AGENTS.md).

## Multibyte legacy encodings

Shift-JIS, GBK, Big5, EUC-KR, EUC-JP, GB18030 and ISO-2022 are named in
`internal/encoding` but not decodable, so a csv in one of them renders as text
only. Neither route is chosen until someone needs CJK csv:

- Generate the tables from Python's codecs: exact, about 340 KB of static
  data, less with the run encoding `pdf_cid_data` uses.
- Share the RKSJ CMaps `pdf_cid_data.cpp` already compiles in: no size cost,
  but extracting them is work, and a character collection's UCS2 map is lossy.

## Large files

Deferred. The renderer caps at `spreadsheet_limit`, so streaming buys nothing
for html output; it matters for open cost and for API consumers that walk the
sheet.

- A row boundary is the one place where "outside quotes" is unambiguous, so
  row-start offsets are the only index needed. Checkpoint about every 1024
  rows and scan forward: a full table for 10 M rows is 80 MB, checkpoints are
  about 80 KB per GB.
- `sheet_dimensions()` needs an exact count, so one full quote-aware scan.
  Make it lazy and build the checkpoints in that pass.
- Unescaping only shrinks, so a field can be unescaped in place in a cached
  window and a `string_view` into it stays valid.
- A csv inside a zip has neither memory data nor a disk path, so it stays
  fully in memory by decision.
