#pragma once

#include <odr/style.hpp>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal::pdf {
struct ParsedFile;
class Object;
struct Page;
struct Annotation;
} // namespace odr::internal::pdf

namespace odr {

class PdfAnnotation;
class PdfPage;

/// An indirect object's number and generation (ISO 32000-1 7.3.10).
struct PdfObjectReference final {
  std::uint32_t id{0};
  std::uint16_t generation{0};

  constexpr PdfObjectReference() noexcept = default;
  constexpr PdfObjectReference(const std::uint32_t id_,
                               const std::uint16_t generation_) noexcept
      : id{id_}, generation{generation_} {}

  bool operator==(const PdfObjectReference &rhs) const = default;
  std::strong_ordering
  operator<=>(const PdfObjectReference &rhs) const = default;

  /// `12 0 R`, as a file writes it.
  [[nodiscard]] std::string to_string() const;
  [[nodiscard]] std::size_t hash() const noexcept;
};

/// A rectangle in user space (ISO 32000-1 7.9.5), its corners normalized so
/// that `x1 <= x2` and `y1 <= y2`.
struct PdfRect final {
  double x1{0};
  double y1{0};
  double x2{0};
  double y2{0};

  bool operator==(const PdfRect &rhs) const = default;

  [[nodiscard]] double width() const noexcept { return x2 - x1; }
  [[nodiscard]] double height() const noexcept { return y2 - y1; }
};

enum class PdfObjectType {
  null,
  boolean,
  integer,
  real,
  string, ///< literal or hexadecimal; the file's spelling is not kept
  name,
  array,
  dictionary, ///< a stream too: its dictionary
  reference,
};

/// @brief An object of a pdf, as the parsed file holds it.
///
/// It shares the parsed file, so @ref resolve needs no other handle. A
/// reference stays a reference until resolved.
class PdfObject final {
public:
  PdfObject(std::shared_ptr<internal::pdf::ParsedFile> file,
            std::shared_ptr<const internal::pdf::Object> root,
            const internal::pdf::Object *object);

  [[nodiscard]] PdfObjectType type() const noexcept;
  [[nodiscard]] bool is_null() const noexcept;

  /// @throws ValueNotStated unless @ref type matches.
  [[nodiscard]] bool as_boolean() const;
  /// @throws ValueNotStated unless @ref type matches.
  [[nodiscard]] std::int64_t as_integer() const;
  /// An integer as well.
  /// @throws ValueNotStated unless the object is a number.
  [[nodiscard]] double as_real() const;
  /// The bytes, decrypted.
  /// @throws ValueNotStated unless @ref type matches.
  [[nodiscard]] std::string as_string() const;
  /// @throws ValueNotStated unless @ref type matches.
  [[nodiscard]] std::string as_name() const;
  /// @throws ValueNotStated unless @ref type matches.
  [[nodiscard]] PdfObjectReference as_reference() const;

  /// The entries of an array or dictionary.
  /// @throws ValueNotStated for any other object.
  [[nodiscard]] std::size_t size() const;
  /// @throws ValueNotStated unless the object is an array.
  /// @throws std::out_of_range past its end.
  [[nodiscard]] PdfObject at(std::size_t index) const;
  /// In sorted order.
  /// @throws ValueNotStated unless the object is a dictionary.
  [[nodiscard]] std::vector<std::string> keys() const;
  /// @throws ValueNotStated unless the object is a dictionary.
  [[nodiscard]] bool has_key(std::string_view key) const;
  /// A null object where the dictionary has no @p key.
  /// @throws ValueNotStated unless the object is a dictionary.
  [[nodiscard]] PdfObject get(std::string_view key) const;

  /// The object a reference points to; any other object unchanged. A free or
  /// absent reference resolves to null.
  [[nodiscard]] PdfObject resolve() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  std::shared_ptr<const internal::pdf::Object> m_root;
  const internal::pdf::Object *m_object{nullptr};
};

/// An annotation of a page (ISO 32000-1 12.5).
class PdfAnnotation final {
public:
  PdfAnnotation(std::shared_ptr<internal::pdf::ParsedFile> file,
                const internal::pdf::Annotation *annotation);

  bool operator==(const PdfAnnotation &rhs) const noexcept;

  /// False for an annotation written directly into the page's `/Annots`.
  [[nodiscard]] bool has_reference() const noexcept;
  /// @throws ValueNotStated if @ref has_reference is false.
  [[nodiscard]] PdfObjectReference reference() const;
  /// `/Subtype`: `Highlight`, `Link`, `Widget`, ...; empty where the file
  /// states none.
  [[nodiscard]] std::string subtype() const;
  [[nodiscard]] bool has_rect() const;
  /// @throws ValueNotStated if @ref has_rect is false.
  [[nodiscard]] PdfRect rect() const;
  [[nodiscard]] bool has_contents() const;
  /// `/Contents`, as UTF-8.
  /// @throws ValueNotStated if @ref has_contents is false.
  [[nodiscard]] std::string contents() const;
  /// False where `/C` is absent or empty, which means transparent.
  [[nodiscard]] bool has_color() const;
  /// @throws ValueNotStated if @ref has_color is false.
  [[nodiscard]] Color color() const;
  [[nodiscard]] PdfObject object() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  const internal::pdf::Annotation *m_annotation{nullptr};
};

/// A page (ISO 32000-1 7.7.3.3).
class PdfPage final {
public:
  PdfPage(std::shared_ptr<internal::pdf::ParsedFile> file, std::size_t index);

  bool operator==(const PdfPage &rhs) const noexcept;

  /// Its place in the document, from 0.
  [[nodiscard]] std::size_t index() const noexcept;
  [[nodiscard]] PdfObjectReference reference() const noexcept;
  /// Inherited where the page states none; US Letter where no ancestor does.
  [[nodiscard]] PdfRect media_box() const noexcept;
  /// What a viewer shows; the media box where the page states none.
  [[nodiscard]] PdfRect crop_box() const noexcept;
  /// Clockwise, as displayed: 0, 90, 180 or 270.
  [[nodiscard]] std::int32_t rotation() const noexcept;
  [[nodiscard]] std::vector<PdfAnnotation> annotations() const;
  [[nodiscard]] PdfObject object() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  std::size_t m_index{0};
};

/// @brief A parsed pdf, read-only.
///
/// Its handles share the parse. The parser fills its caches as they read, so
/// one document and its handles are used from one thread at a time.
class PdfDocument final {
public:
  explicit PdfDocument(std::shared_ptr<internal::pdf::ParsedFile> file);

  [[nodiscard]] std::size_t page_count() const noexcept;
  /// @throws std::out_of_range past the last page.
  [[nodiscard]] PdfPage page(std::size_t index) const;
  [[nodiscard]] std::vector<PdfPage> pages() const;

  [[nodiscard]] PdfObject trailer() const;
  [[nodiscard]] PdfObject catalog() const;
  /// A null object for a free or absent reference.
  [[nodiscard]] PdfObject object(PdfObjectReference reference) const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
};

} // namespace odr

template <> struct std::hash<odr::PdfObjectReference> {
  std::size_t operator()(const odr::PdfObjectReference &k) const noexcept;
};
