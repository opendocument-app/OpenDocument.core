#pragma once

#include <odr/style.hpp>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace odr::internal::pdf {
struct ParsedFile;
class Object;
struct Annotation;
struct Font;
struct XObject;
struct TextElement;
struct PathElement;
struct ImageElement;
struct ShadingElement;
struct GroupElement;
} // namespace odr::internal::pdf

namespace odr {

class PdfAnnotation;
class PdfFont;
class PdfImage;
class PdfPage;
class PdfPageEdit;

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

/// A transformation matrix `[a b c d e f]` (ISO 32000-1 8.3.4), mapping a
/// point `(x, y)` to `(a x + c y + e, b x + d y + f)`.
struct PdfMatrix final {
  double a{1};
  double b{0};
  double c{0};
  double d{1};
  double e{0};
  double f{0};

  bool operator==(const PdfMatrix &rhs) const = default;
};

struct PdfPoint final {
  double x{0};
  double y{0};

  bool operator==(const PdfPoint &rhs) const = default;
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

/// `Tr` (ISO 32000-1 9.3.6).
enum class PdfTextRenderingMode {
  fill = 0,
  stroke = 1,
  fill_stroke = 2,
  invisible = 3,
  fill_clip = 4,
  stroke_clip = 5,
  fill_stroke_clip = 6,
  clip = 7,
};

/// `J` (ISO 32000-1 8.4.3.3).
enum class PdfLineCap {
  butt = 0,
  round = 1,
  projecting_square = 2,
};

/// `j` (ISO 32000-1 8.4.3.4).
enum class PdfLineJoin {
  miter = 0,
  round = 1,
  bevel = 2,
};

enum class PdfPathSegmentType {
  line,
  cubic,
};

/// One segment of a subpath, in user space.
struct PdfPathSegment final {
  PdfPathSegmentType type{PdfPathSegmentType::line};
  PdfPoint control1; ///< a cubic's first control point
  PdfPoint control2; ///< a cubic's second control point
  PdfPoint end;

  bool operator==(const PdfPathSegment &rhs) const = default;
};

/// A subpath (ISO 32000-1 8.5.2.1), in user space.
struct PdfSubpath final {
  PdfPoint start;
  std::vector<PdfPathSegment> segments;
  bool closed{false};

  bool operator==(const PdfSubpath &rhs) const = default;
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

/// A font a page names in its resources.
class PdfFont final {
public:
  PdfFont(std::shared_ptr<internal::pdf::ParsedFile> file,
          const internal::pdf::Font *font);

  bool operator==(const PdfFont &rhs) const noexcept;

  /// False for a font written directly into its resource dictionary.
  [[nodiscard]] bool has_reference() const noexcept;
  /// @throws ValueNotStated if @ref has_reference is false.
  [[nodiscard]] PdfObjectReference reference() const;
  /// `/Subtype`: `Type1`, `TrueType`, `Type0`, `Type3`, ...
  [[nodiscard]] std::string subtype() const;
  [[nodiscard]] bool has_name() const;
  /// `/BaseFont`, with a subset's `ABCDEF+` tag.
  /// @throws ValueNotStated if @ref has_name is false.
  [[nodiscard]] std::string name() const;
  /// Whether the file carries the font program, or a Type3 font its glyphs.
  [[nodiscard]] bool is_embedded() const noexcept;
  [[nodiscard]] PdfObject object() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  const internal::pdf::Font *m_font{nullptr};
};

/// An image XObject.
class PdfImage final {
public:
  PdfImage(std::shared_ptr<internal::pdf::ParsedFile> file,
           const internal::pdf::XObject *image);

  bool operator==(const PdfImage &rhs) const noexcept;

  [[nodiscard]] PdfObjectReference reference() const noexcept;
  /// In samples, `/Width`; 0 where the file states none.
  [[nodiscard]] std::int64_t width() const;
  /// In samples, `/Height`; 0 where the file states none.
  [[nodiscard]] std::int64_t height() const;
  /// A browser-readable JPEG (converted to RGB where needed), without its
  /// soft mask, or a PNG with its mask applied. Empty for a
  /// stencil mask and where the image cannot be decoded.
  /// The first call decodes the image.
  [[nodiscard]] const std::string &data() const;
  /// `image/jpeg` or `image/png`; empty with @ref data.
  [[nodiscard]] const std::string &mime_type() const;
  [[nodiscard]] PdfObject object() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  const internal::pdf::XObject *m_image{nullptr};
};

/// A run of text one show-text operator paints (ISO 32000-1 9.4.3).
class PdfText final {
public:
  PdfText(const std::shared_ptr<internal::pdf::ParsedFile> &file,
          internal::pdf::TextElement &&text);

  /// Text space to user space, without the font size.
  [[nodiscard]] const PdfMatrix &transform() const noexcept;
  /// False where the font the run names is not in the resources.
  [[nodiscard]] bool has_font() const noexcept;
  /// @throws ValueNotStated if @ref has_font is false.
  [[nodiscard]] PdfFont font() const;
  [[nodiscard]] double size() const noexcept;
  /// Empty where the file maps the codes to no Unicode.
  [[nodiscard]] const std::string &text() const noexcept;
  /// The advance in text space.
  [[nodiscard]] double width() const noexcept;
  [[nodiscard]] PdfTextRenderingMode rendering_mode() const noexcept;
  [[nodiscard]] Color fill_color() const noexcept;
  [[nodiscard]] Color stroke_color() const noexcept;
  [[nodiscard]] double fill_alpha() const noexcept;
  [[nodiscard]] double stroke_alpha() const noexcept;

private:
  PdfMatrix m_transform;
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  const internal::pdf::Font *m_font{nullptr};
  double m_size{0};
  std::string m_text;
  double m_width{0};
  PdfTextRenderingMode m_rendering_mode{PdfTextRenderingMode::fill};
  Color m_fill_color;
  Color m_stroke_color;
  double m_fill_alpha{1};
  double m_stroke_alpha{1};
};

/// A path one painting operator paints (ISO 32000-1 8.5.3).
class PdfPath final {
public:
  explicit PdfPath(const internal::pdf::PathElement &path);

  [[nodiscard]] const std::vector<PdfSubpath> &subpaths() const noexcept;
  [[nodiscard]] bool fill() const noexcept;
  [[nodiscard]] bool stroke() const noexcept;
  /// The even-odd rule fills, else the nonzero winding number rule.
  [[nodiscard]] bool even_odd() const noexcept;
  /// Whether a pattern fills, which @ref fill_color does not describe.
  [[nodiscard]] bool has_fill_pattern() const noexcept;
  [[nodiscard]] Color fill_color() const noexcept;
  [[nodiscard]] Color stroke_color() const noexcept;
  [[nodiscard]] double fill_alpha() const noexcept;
  [[nodiscard]] double stroke_alpha() const noexcept;
  /// In user space; 0 is the thinnest line a device draws.
  [[nodiscard]] double line_width() const noexcept;
  [[nodiscard]] PdfLineCap line_cap() const noexcept;
  [[nodiscard]] PdfLineJoin line_join() const noexcept;
  [[nodiscard]] double miter_limit() const noexcept;
  /// In user space; empty for a solid line.
  [[nodiscard]] const std::vector<double> &dash_array() const noexcept;
  [[nodiscard]] double dash_phase() const noexcept;

private:
  std::vector<PdfSubpath> m_subpaths;
  bool m_fill{false};
  bool m_stroke{false};
  bool m_even_odd{false};
  bool m_fill_pattern{false};
  Color m_fill_color;
  Color m_stroke_color;
  double m_fill_alpha{1};
  double m_stroke_alpha{1};
  double m_line_width{1};
  PdfLineCap m_line_cap{PdfLineCap::butt};
  PdfLineJoin m_line_join{PdfLineJoin::miter};
  double m_miter_limit{10};
  std::vector<double> m_dash_array;
  double m_dash_phase{0};
};

/// An image painted by `Do` or written inline (ISO 32000-1 8.9.5, 8.9.7).
class PdfImageDraw final {
public:
  PdfImageDraw(const std::shared_ptr<internal::pdf::ParsedFile> &file,
               internal::pdf::ImageElement &&image);

  /// The image's unit square to user space.
  [[nodiscard]] const PdfMatrix &transform() const noexcept;
  [[nodiscard]] double alpha() const noexcept;
  /// As @ref PdfImage::data, with a stencil mask painted in its colour.
  [[nodiscard]] const std::string &data() const noexcept;
  [[nodiscard]] const std::string &mime_type() const noexcept;
  /// False for an inline image and a stencil mask.
  [[nodiscard]] bool has_image() const noexcept;
  /// @throws ValueNotStated if @ref has_image is false.
  [[nodiscard]] PdfImage image() const;

private:
  PdfMatrix m_transform;
  double m_alpha{1};
  std::string m_data;
  std::string m_mime_type;
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  const internal::pdf::XObject *m_image{nullptr};
};

/// A shading painted over the clip by `sh` (ISO 32000-1 8.7.4.2).
class PdfShadingFill final {
public:
  explicit PdfShadingFill(const internal::pdf::ShadingElement &shading);

  /// Shading space to user space.
  [[nodiscard]] const PdfMatrix &transform() const noexcept;
  [[nodiscard]] double alpha() const noexcept;

private:
  PdfMatrix m_transform;
  double m_alpha{1};
};

class PdfGroup;

/// One thing a page paints, in paint order.
using PdfContent =
    std::variant<PdfText, PdfPath, PdfImageDraw, PdfShadingFill, PdfGroup>;

/// A transparency group, painted as a unit (ISO 32000-1 11.6.6).
class PdfGroup final {
public:
  PdfGroup(const std::shared_ptr<internal::pdf::ParsedFile> &file,
           const internal::pdf::GroupElement &group);

  [[nodiscard]] const std::vector<PdfContent> &content() const noexcept;
  [[nodiscard]] double alpha() const noexcept;

private:
  std::shared_ptr<const std::vector<PdfContent>> m_content;
  double m_alpha{1};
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
  /// What its normal appearance paints, in the page's user space. Empty for
  /// a hidden annotation or one without an appearance.
  [[nodiscard]] std::vector<PdfContent> content() const;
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
  /// The fonts its resources name, by resource name. Not those of a form it
  /// paints.
  [[nodiscard]] std::vector<PdfFont> fonts() const;
  /// The images its resources name, by resource name. Not those of a form it
  /// paints.
  [[nodiscard]] std::vector<PdfImage> images() const;
  /// What its content stream paints, in paint order. Extracted on each call.
  /// Without its annotations, see @ref PdfAnnotation::content.
  [[nodiscard]] std::vector<PdfContent> content() const;
  [[nodiscard]] PdfObject object() const;

private:
  std::shared_ptr<internal::pdf::ParsedFile> m_file;
  std::size_t m_index{0};

  friend void write_pdf(std::span<const PdfPageEdit> pages, std::ostream &out);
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

/// A page for @ref write_pdf to write.
class PdfPageEdit final {
public:
  [[nodiscard]] static PdfPageEdit of(PdfPage page);
  /// It takes the size and rotation of the page before it, or of the first that
  /// is not blank.
  [[nodiscard]] static PdfPageEdit blank();

  /// Turned clockwise by @p degrees more, a multiple of 90.
  [[nodiscard]] PdfPageEdit rotated(std::int32_t degrees) const;

  [[nodiscard]] bool is_blank() const noexcept;
  /// @throws ValueNotStated if @ref is_blank.
  [[nodiscard]] const PdfPage &page() const;
  /// What is added to the rotation of the page, less than a full turn.
  [[nodiscard]] std::int32_t rotation() const noexcept;

private:
  PdfPageEdit() = default;

  std::optional<PdfPage> m_page;
  std::int32_t m_rotation{0};
};

/// Writes @p pages, in order, as a new pdf without encryption:
/// ```cpp
/// const std::vector pages{PdfPageEdit::of(a.page(0)), PdfPageEdit::blank(),
///                         PdfPageEdit::of(b.page(4)).rotated(90)};
/// write_pdf(pages, out);
/// ```
/// They may be of several documents, and a page may be there twice. Each brings
/// what it uses, as in @ref PdfFile::export_pages. The document information and
/// the language are those of the first page's document. Pages of one
/// @ref PdfDocument share what they have in common and keep the links between
/// them; two documents of the same file do not. @ref PdfFile::permissions are
/// the caller's to respect.
/// Writes as it goes, so @p out is incomplete after an exception.
/// @throws std::invalid_argument without a page that is not blank, or for a
/// rotation that is no multiple of 90.
void write_pdf(std::span<const PdfPageEdit> pages, std::ostream &out);

} // namespace odr

template <> struct std::hash<odr::PdfObjectReference> {
  std::size_t operator()(const odr::PdfObjectReference &k) const noexcept;
};
