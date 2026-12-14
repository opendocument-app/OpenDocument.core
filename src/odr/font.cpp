#include <odr/font.hpp>

#include <odr/exceptions.hpp>

#include <utility>

namespace odr {

FontFace::FontFace(std::string family, std::string location,
                   const FontWeight weight, const FontStyle style,
                   const bool url)
    : m_family{std::move(family)}, m_location{std::move(location)},
      m_weight{weight}, m_style{style}, m_url{url} {}

FontFace FontFace::file(std::string family, std::string path,
                        const FontWeight weight, const FontStyle style) {
  return {std::move(family), std::move(path), weight, style, false};
}

FontFace FontFace::url(std::string family, std::string url,
                       const FontWeight weight, const FontStyle style) {
  return {std::move(family), std::move(url), weight, style, true};
}

const std::string &FontFace::family() const noexcept { return m_family; }

FontWeight FontFace::weight() const noexcept { return m_weight; }

FontStyle FontFace::style() const noexcept { return m_style; }

const std::string &FontFace::location() const noexcept { return m_location; }

bool FontFace::is_url() const noexcept { return m_url; }

FontSource::FontSource(const Type type) : m_type{type} {}

FontSource FontSource::document() { return FontSource(Type::document); }

FontSource FontSource::directory(std::string path) {
  FontSource result(Type::directory);
  result.m_path = std::move(path);
  return result;
}

FontSource FontSource::faces(std::vector<FontFace> faces) {
  FontSource result(Type::faces);
  result.m_faces = std::move(faces);
  return result;
}

FontSource FontSource::system() { return FontSource(Type::system); }

FontSource::Type FontSource::type() const noexcept { return m_type; }

const std::string &FontSource::path() const {
  if (m_type != Type::directory) {
    throw ValueNotStated();
  }
  return m_path;
}

const std::vector<FontFace> &FontSource::faces() const {
  if (m_type != Type::faces) {
    throw ValueNotStated();
  }
  return m_faces;
}

} // namespace odr
