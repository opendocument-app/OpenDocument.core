### Formats and rendering

- `HtmlConfig::fragment` writes a view as an element to put into another page:
  its styles and its content, without `<html>`, `<head>` and scripts. With a
  `name_suffix` of its own for each, a page holds any number of views, created
  with `odr.create`.
