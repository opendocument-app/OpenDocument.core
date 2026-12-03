#include <odr/internal/zip/zip_exceptions.hpp>

namespace odr::internal::zip {

ZipWriteError::ZipWriteError(const char *message) : m_message{message} {}

const char *ZipWriteError::what() const noexcept { return m_message; }

} // namespace odr::internal::zip
