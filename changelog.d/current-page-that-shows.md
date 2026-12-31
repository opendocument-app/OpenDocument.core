### Host page API

- With all pages in one column, `odr.getPage()` answers the next page once less
  than half of the one at the top of the window shows. So do the page counter,
  the slide that `odr.editing` works on without a `page`, and the slide a show
  starts at. `getPosition()` is unchanged.
