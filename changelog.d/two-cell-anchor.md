### Spreadsheets

- Pictures and lines of a `.xlsx` sit at the cell they are anchored to. They
  were placed by the column widths of Excel, which are not those of the page,
  so a picture could cover other cells. One that states no size, as openpyxl
  writes it, is shown. `Frame::x` and `y` count from `Frame::anchor_cell`.
