### Editing

- An element of an OpenDocument master page has the same id on every platform.
  It followed the order of a hash map, so a session between platforms could
  address another element.

### Formats and rendering

- A pdf and a formula are computed the same on every platform. On arm64 a
  coordinate could differ in the last digit, and on x86-64 `MOD(3,0.1)` of an
  xlsx was 0 where it has no certain answer.
