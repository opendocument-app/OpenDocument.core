### Formats and rendering

- Every style rule starts at `.odr-document`, the class of `<body>`, instead of
  `body`, `:root` or a bare element. The `--odr-*` variables are stated there
  too: an override on `:root` no longer wins, one on `.odr-document` does.
