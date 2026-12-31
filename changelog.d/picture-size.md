### Host page API

- `odr.editing.insertImage` takes a picture without `width` and `height`: it
  gets the size of the file, no wider than the text and no larger than the page.
  With only one of them, the other follows from the proportions of the file.
