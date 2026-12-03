#pragma once

#include <odr/pdf.hpp>

#include <concepts>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace odr::internal::pdf {

using UnsignedInteger = std::uint64_t;
using Integer = std::int64_t;
using Real = double;
using Boolean = bool;

struct StandardString final {
  std::string string;

  explicit StandardString(std::string _string) : string{std::move(_string)} {}

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;
};

struct HexString final {
  std::string string;

  explicit HexString(std::string _string) : string{std::move(_string)} {}

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;
};

struct Name final {
  std::string string;

  explicit Name(std::string _string) : string{std::move(_string)} {}

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;
};

using ObjectReference = PdfObjectReference;

class Array;
class Dictionary;

template <typename T>
concept ObjectType = std::same_as<T, Boolean> || std::same_as<T, Integer> ||
                     std::same_as<T, Real> || std::same_as<T, StandardString> ||
                     std::same_as<T, HexString> || std::same_as<T, Name> ||
                     std::same_as<T, Array> || std::same_as<T, Dictionary> ||
                     std::same_as<T, ObjectReference>;

/// A `T` on the heap with value semantics, so @ref Object can hold the types
/// that hold it.
template <typename T> class Boxed final {
public:
  explicit Boxed(T value) : m_value{std::make_unique<T>(std::move(value))} {}
  Boxed(const Boxed &other) : m_value{std::make_unique<T>(*other.m_value)} {}
  Boxed(Boxed &&) noexcept;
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

// Defaulted in the class they would be constexpr, and instantiated while `T`
// is incomplete.
template <typename T> Boxed<T>::Boxed(Boxed &&) noexcept = default;
template <typename T> Boxed<T>::~Boxed() = default;

class Object final {
public:
  /// Not `std::any`: on Apple arm64 its `type_info` comparison fails for a
  /// public type a consumer built with hidden visibility names too.
  using Holder = std::variant<std::monostate, Boolean, Integer, Real,
                              StandardString, HexString, Name, ObjectReference,
                              Boxed<Array>, Boxed<Dictionary>>;

  static const Object &null() {
    static const Object cache{};
    return cache;
  }

  Object() = default;
  explicit Object(Boolean boolean) : m_holder{boolean} {}
  explicit Object(Integer integer) : m_holder{integer} {}
  explicit Object(Real real) : m_holder{real} {}
  explicit Object(StandardString string) : m_holder{std::move(string)} {}
  explicit Object(HexString string) : m_holder{std::move(string)} {}
  explicit Object(Name name) : m_holder{std::move(name)} {}
  explicit Object(Array);
  explicit Object(Dictionary);
  explicit Object(ObjectReference reference) : m_holder{reference} {}

  template <ObjectType T> [[nodiscard]] bool is() const {
    return std::holds_alternative<Stored<T>>(m_holder);
  }
  template <ObjectType T> [[nodiscard]] const T &as() const & {
    return unboxed<T>(std::get<Stored<T>>(m_holder));
  }
  template <ObjectType T> [[nodiscard]] T &as() & {
    return unboxed<T>(std::get<Stored<T>>(m_holder));
  }
  template <ObjectType T> [[nodiscard]] T &&as() && {
    return std::move(as<T>());
  }
  template <ObjectType T> [[nodiscard]] const T *as_ptr() const & {
    return is<T>() ? &as<T>() : nullptr;
  }
  template <ObjectType T> [[nodiscard]] T *as_ptr() & {
    return is<T>() ? &as<T>() : nullptr;
  }
  template <ObjectType T> [[nodiscard]] std::optional<T> as_opt() const & {
    return is<T>() ? std::optional<T>(as<T>()) : std::nullopt;
  }
  template <ObjectType T> [[nodiscard]] std::optional<T> as_opt() && {
    return is<T>() ? std::optional<T>(std::move(as<T>())) : std::nullopt;
  }

  [[nodiscard]] bool is_null() const {
    return std::holds_alternative<std::monostate>(m_holder);
  }
  [[nodiscard]] bool is_bool() const { return is<Boolean>(); }
  [[nodiscard]] bool is_integer() const { return is<Integer>(); }
  [[nodiscard]] bool is_real() const { return is<Real>() || is_integer(); }
  [[nodiscard]] bool is_standard_string() const { return is<StandardString>(); }
  [[nodiscard]] bool is_hex_string() const { return is<HexString>(); }
  [[nodiscard]] bool is_name() const { return is<Name>(); }
  [[nodiscard]] bool is_string() const {
    return is_standard_string() || is_hex_string() || is_name();
  }
  [[nodiscard]] bool is_array() const { return is<Array>(); }
  [[nodiscard]] bool is_dictionary() const { return is<Dictionary>(); }
  [[nodiscard]] bool is_reference() const { return is<ObjectReference>(); }

  [[nodiscard]] Boolean as_bool() const { return as<Boolean>(); }
  [[nodiscard]] Integer as_integer() const { return as<Integer>(); }
  [[nodiscard]] Real as_real() const {
    return is<Real>() ? as<Real>() : static_cast<Real>(as_integer());
  }
  [[nodiscard]] const std::string &as_standard_string() const & {
    return as<StandardString>().string;
  }
  [[nodiscard]] const std::string &as_hex_string() const & {
    return as<HexString>().string;
  }
  [[nodiscard]] const std::string &as_name() const & {
    return as<Name>().string;
  }
  [[nodiscard]] const std::string &as_string() const &;
  [[nodiscard]] const Array &as_array() const & { return as<Array>(); }
  [[nodiscard]] const Dictionary &as_dictionary() const & {
    return as<Dictionary>();
  }
  [[nodiscard]] const ObjectReference &as_reference() const {
    return as<ObjectReference>();
  }

  [[nodiscard]] std::string &as_standard_string() & {
    return as<StandardString>().string;
  }
  [[nodiscard]] std::string &as_hex_string() & {
    return as<HexString>().string;
  }
  [[nodiscard]] std::string &as_name() & { return as<Name>().string; }
  [[nodiscard]] std::string &as_string() &;
  Array &as_array() & { return as<Array>(); }
  Dictionary &as_dictionary() & { return as<Dictionary>(); }

  [[nodiscard]] std::string &&as_standard_string() && {
    return std::move(*this).as<StandardString>().string;
  }
  [[nodiscard]] std::string &&as_hex_string() && {
    return std::move(*this).as<HexString>().string;
  }
  [[nodiscard]] std::string &&as_name() && {
    return std::move(*this).as<Name>().string;
  }
  [[nodiscard]] std::string &&as_string() &&;
  Array &&as_array() && { return std::move(*this).as<Array>(); }
  Dictionary &&as_dictionary() && { return std::move(*this).as<Dictionary>(); }

  [[nodiscard]] std::optional<Boolean> as_bool_opt() const {
    return as_opt<Boolean>();
  }
  [[nodiscard]] std::optional<Integer> as_integer_opt() const {
    return as_opt<Integer>();
  }
  [[nodiscard]] std::optional<Real> as_real_opt() const {
    if (is<Real>()) {
      return as<Real>();
    }
    if (const Integer *integer = as_ptr<Integer>()) {
      return static_cast<Real>(*integer);
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<ObjectReference> as_reference_opt() const {
    return as_opt<ObjectReference>();
  }

  [[nodiscard]] std::optional<std::string> as_standard_string_opt() && {
    return std::move(*this).string_opt<StandardString>();
  }
  [[nodiscard]] std::optional<std::string> as_hex_string_opt() && {
    return std::move(*this).string_opt<HexString>();
  }
  [[nodiscard]] std::optional<std::string> as_name_opt() && {
    return std::move(*this).string_opt<Name>();
  }
  [[nodiscard]] std::optional<std::string> as_string_opt() &&;

  [[nodiscard]] const Array *as_array_ptr() const & { return as_ptr<Array>(); }
  [[nodiscard]] const Dictionary *as_dictionary_ptr() const & {
    return as_ptr<Dictionary>();
  }

  Array *as_array_ptr() & { return as_ptr<Array>(); }
  Dictionary *as_dictionary_ptr() & { return as_ptr<Dictionary>(); }

  /// The elements of an array `Object` as doubles, in order (each via
  /// `Object::as_real`). Returns an empty vector when `object` is not an array.
  /// Convenience for the many PDF arrays that are plain number lists
  /// (`/Decode`,
  /// `/Coords`, `/Domain`, `/Background`, a colour-key `/Mask`, ...).
  std::vector<double> as_reals() const;

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;

private:
  template <typename T>
  static constexpr bool is_boxed =
      std::same_as<T, Array> || std::same_as<T, Dictionary>;
  template <typename T>
  using Stored = std::conditional_t<is_boxed<T>, Boxed<T>, T>;

  template <typename T> static auto &unboxed(auto &stored) {
    if constexpr (is_boxed<T>) {
      return *stored;
    } else {
      return stored;
    }
  }

  template <ObjectType T>
  [[nodiscard]] std::optional<std::string> string_opt() && {
    if (T *string = as_ptr<T>()) {
      return std::move(string->string);
    }
    return std::nullopt;
  }

  Holder m_holder;
};

class Array final {
public:
  using Holder = std::vector<Object>;

  Array() = default;
  explicit Array(Holder holder) : m_holder{std::move(holder)} {}
  Array(const Array &) = default;
  Array(Array &&) = default;

  Array &operator=(const Array &) = default;
  Array &operator=(Array &&) = default;

  [[nodiscard]] auto &holder(this auto &self) { return self.m_holder; }

  [[nodiscard]] std::size_t size() const { return m_holder.size(); }
  [[nodiscard]] bool empty() const { return m_holder.empty(); }
  [[nodiscard]] auto begin(this auto &self) { return self.m_holder.begin(); }
  [[nodiscard]] auto end(this auto &self) { return self.m_holder.end(); }

  [[nodiscard]] auto &operator[](this auto &self, const std::size_t i) {
    return self.m_holder.at(i);
  }

  [[nodiscard]] auto &front(this auto &self) { return self.m_holder.front(); }
  [[nodiscard]] auto &back(this auto &self) { return self.m_holder.back(); }

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;

private:
  Holder m_holder;
};

class Dictionary final {
public:
  using Holder = std::map<std::string, Object>;

  Dictionary() = default;
  explicit Dictionary(Holder holder) : m_holder{std::move(holder)} {}

  [[nodiscard]] auto &holder(this auto &self) { return self.m_holder; }

  [[nodiscard]] std::size_t size() const { return m_holder.size(); }

  [[nodiscard]] auto begin(this auto &self) { return self.m_holder.begin(); }
  [[nodiscard]] auto end(this auto &self) { return self.m_holder.end(); }

  /// Inserts a null when the key is absent — `at` is the one that throws.
  Object &operator[](const std::string &name) { return m_holder[name]; }
  const Object &operator[](const std::string &name) const {
    return m_holder.at(name);
  }

  [[nodiscard]] auto &at(this auto &self, const std::string &name) {
    return self.m_holder.at(name);
  }

  [[nodiscard]] auto find(this auto &self, const std::string &name) {
    return self.m_holder.find(name);
  }

  [[nodiscard]] bool has_key(const std::string &name) const {
    return m_holder.contains(name);
  }
  [[nodiscard]] bool has_value(const std::string &name) const {
    const auto it = find(name);
    return it != end() && !it->second.is_null();
  }

  [[nodiscard]] Object &get_emplace(const std::string &name,
                                    Object default_value = Object::null()) {
    const auto [it, success] = m_holder.try_emplace(name, default_value);
    return it->second;
  }
  [[nodiscard]] const Object &
  get(const std::string &name,
      const Object &default_value = Object::null()) const {
    const auto it = find(name);
    return it != end() ? it->second : default_value;
  }

  void to_stream(std::ostream &) const;
  [[nodiscard]] std::string to_string() const;

private:
  Holder m_holder;
};

std::ostream &operator<<(std::ostream &, const StandardString &);
std::ostream &operator<<(std::ostream &, const HexString &);
std::ostream &operator<<(std::ostream &, const Name &);
std::ostream &operator<<(std::ostream &, const Object &);
std::ostream &operator<<(std::ostream &, const Array &);
std::ostream &operator<<(std::ostream &, const Dictionary &);

} // namespace odr::internal::pdf

namespace odr {
std::ostream &operator<<(std::ostream &, const PdfObjectReference &);
} // namespace odr
