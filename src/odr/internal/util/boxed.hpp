#pragma once

#include <memory>
#include <utility>

namespace odr::internal::util {

/// A `T` on the heap that copies like a value, so a type can hold itself, for
/// instance through a `std::variant`. Must not be read once moved from.
template <typename T> class Boxed final {
public:
  explicit Boxed(T value) : m_value{std::make_unique<T>(std::move(value))} {}
  Boxed(const Boxed &other) : m_value{std::make_unique<T>(*other.m_value)} {}
  Boxed(Boxed &&) noexcept = default;
  ~Boxed();

  Boxed &operator=(Boxed other) noexcept {
    m_value = std::move(other.m_value);
    return *this;
  }

  [[nodiscard]] T &operator*() { return *m_value; }
  [[nodiscard]] const T &operator*() const { return *m_value; }

private:
  std::unique_ptr<T> m_value;
};

// Defaulted in the class it would be constexpr, which compilers instantiate
// early, while `T` is still incomplete.
template <typename T> Boxed<T>::~Boxed() = default;

} // namespace odr::internal::util
