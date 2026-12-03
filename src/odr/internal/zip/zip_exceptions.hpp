#pragma once

#include <odr/exceptions.hpp>

namespace odr::internal::zip {

struct ZipWriteError final : ZipSaveError {
  /// @p message has static storage, as miniz's error strings do.
  explicit ZipWriteError(const char *message);

  [[nodiscard]] const char *what() const noexcept override;

private:
  const char *m_message{nullptr};
};

} // namespace odr::internal::zip
