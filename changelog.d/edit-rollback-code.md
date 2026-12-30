### Editing

- **Breaking**: an edit that is refused after a part that cannot be taken back
  throws `EditRollbackFailed`, with a code of its own, where it was a
  `std::invalid_argument` that only its message told apart. It is
  `ODRError.editRollbackFailed` in Swift, `OdrException.EditRollbackFailed` in
  Java and `EditRollbackFailedError` in Python.
