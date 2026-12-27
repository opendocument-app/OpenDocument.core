#pragma once

#include <mutex>
#include <type_traits>
#include <utility>

namespace odr::internal::util {

/// A value made by the first @ref get and kept, which a const reader may fill.
/// Safe across threads; a `make` that throws leaves it to the next @ref get.
template <typename T> class Lazy final {
public:
  Lazy() = default;
  /// Takes the value over if it is made. Not safe against a @ref get of
  /// @p other.
  Lazy(Lazy &&other) noexcept(std::is_nothrow_move_constructible_v<T>)
      : m_made{other.m_made}, m_value{std::move(other.m_value)} {}

  template <typename Make> [[nodiscard]] const T &get(Make &&make) const {
    std::call_once(m_once, [&] {
      if (!m_made) {
        m_value = std::forward<Make>(make)();
        m_made = true;
      }
    });
    return m_value;
  }

private:
  mutable std::once_flag m_once;
  mutable bool m_made{false};
  mutable T m_value{};
};

} // namespace odr::internal::util
