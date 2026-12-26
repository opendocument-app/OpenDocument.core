### Host page API

- `odr.annotation.movePage`, `rotatePage` and `removePage`, and
  `odr.editing.moveSlide` and `removeSlide`, also take a list of pages, as
  one undo step. Moved pages land together, in the order they are in.
