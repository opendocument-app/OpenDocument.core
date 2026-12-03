#pragma once

#include <odr/internal/zip/zip_util.hpp>

#include <miniz/miniz.h>
#include <miniz/miniz_zip.h>

namespace odr::internal::zip::util {

/// The miniz state behind @ref Archive, for `zip_util.cpp` and white-box tests.
struct Archive::Reader {
  /// Copied by each reader for its own error state; the directory it points
  /// at is shared and never written after `mz_zip_reader_init`.
  mz_zip_archive zip{};

  Reader() = default;
  Reader(const Reader &) = delete;
  Reader &operator=(const Reader &) = delete;
  ~Reader() { mz_zip_end(&zip); }
};

} // namespace odr::internal::zip::util
