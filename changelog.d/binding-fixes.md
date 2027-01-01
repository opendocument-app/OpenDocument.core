### Bindings

- Swift and Objective-C refuse text with half an emoji, as Java does.
  `setContent` wrote an empty text and reported success.
- Java's `DecodedFile.editableContent` keeps the document it is given alive
  during the call.
- Java's `Text.setStyle`, and the cell, row and column styles of a `Sheet`,
  refuse a text style that states `hidden`, as the other bindings do. They
  ignored the field.
