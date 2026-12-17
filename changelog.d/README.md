# changelog.d

One file per pull request, named after its branch: `list-labels-in-swift.md`.
It holds the entries as they will read in `CHANGELOG.md`, under the group they
belong to:

```md
### Bindings

- Swift's `Paragraph.listLabel` is a label of format `none` where the level
  states none.
```

A file of its own per pull request means two pull requests never edit the same
lines. `scripts/changelog.py` prints what the next section says, with the groups
of all files merged by name. The release run writes the entries into
`CHANGELOG.md` and deletes the files.
