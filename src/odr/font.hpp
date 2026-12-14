#pragma once

#include <odr/style.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace odr {

/// Source flavor of a font program.
enum class FontFormat {
  unknown,
  truetype,     ///< SFNT with `glyf` outlines (incl. CIDFontType2)
  opentype_cff, ///< SFNT wrapping a `CFF ` table (`OTTO`)
  cff,          ///< bare CFF / Type1C
  type1,        ///< Type1 / `eexec`
};

/// Glyph-space bounding box, in font design units.
struct FontBBox {
  std::int16_t x_min{};
  std::int16_t y_min{};
  std::int16_t x_max{};
  std::int16_t y_max{};
};

/// A font file a @ref FontSource offers, and the face it serves.
class FontFace final {
public:
  /// A file on this machine.
  static FontFace file(std::string family, std::string path,
                       FontWeight weight = FontWeight::normal,
                       FontStyle style = FontStyle::normal);
  /// A URL; the consumer decides when and how to fetch it.
  static FontFace url(std::string family, std::string url,
                      FontWeight weight = FontWeight::normal,
                      FontStyle style = FontStyle::normal);

  [[nodiscard]] const std::string &family() const noexcept;
  [[nodiscard]] FontWeight weight() const noexcept;
  [[nodiscard]] FontStyle style() const noexcept;
  /// The file's path, or the url.
  [[nodiscard]] const std::string &location() const noexcept;
  [[nodiscard]] bool is_url() const noexcept;

private:
  FontFace(std::string family, std::string location, FontWeight weight,
           FontStyle style, bool url);

  std::string m_family;
  std::string m_location;
  FontWeight m_weight{FontWeight::normal};
  FontStyle m_style{FontStyle::normal};
  bool m_url{false};
};

/// A source of fonts. Consumers choose how to resolve and order sources.
class FontSource final {
public:
  enum class Type {
    document,  ///< the fonts the document embeds
    directory, ///< the font files in a directory
    faces,     ///< faces the host lists
    system,    ///< the fonts installed where the consumer renders
  };

  static FontSource document();
  /// The TrueType and OpenType files in @p path, read for the family, weight
  /// and style they serve.
  static FontSource directory(std::string path);
  static FontSource faces(std::vector<FontFace> faces);
  static FontSource system();

  [[nodiscard]] Type type() const noexcept;
  /// The directory of a `directory` source.
  /// @throws ValueNotStated for any other.
  [[nodiscard]] const std::string &path() const;
  /// The faces of a `faces` source.
  /// @throws ValueNotStated for any other.
  [[nodiscard]] const std::vector<FontFace> &faces() const;

private:
  explicit FontSource(Type type);

  Type m_type{Type::system};
  std::string m_path;
  std::vector<FontFace> m_faces;
};

} // namespace odr
