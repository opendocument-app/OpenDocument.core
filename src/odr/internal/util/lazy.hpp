#pragma once

#include <mutex>
#include <utility>

namespace odr::internal::util {

/// A value made by the first @ref get and kept, which a const reader may fill.
/// Safe across threads; a `make` that throws leaves it to the next @ref get.
template <typename T> class Lazy final {
public:
  template <typename Make> [[nodiscard]] const T &get(Make &&make) const {
    std::call_once(m_once, [&] { m_value = std::forward<Make>(make)(); });
    return m_value;
  }

private:
  mutable std::once_flag m_once;
  mutable T m_value{};
};

} // namespace odr::internal::util
