#include <odr/internal/html/font_faces.hpp>

#include <odr/document.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/html/common.hpp>
#include <odr/internal/html/html_service.hpp>
#include <odr/internal/html/html_writer.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>

namespace odr::internal {

namespace {

/// Fonts made to the metrics of one another, so each lays out text as the
/// others do.
constexpr std::array<std::array<std::string_view, 4>, 7> metric_families{{
    {"Arial", "Liberation Sans", "Arimo", "Helvetica"},
    {"Helvetica", "Arial", "Liberation Sans", "Arimo"},
    {"Times New Roman", "Liberation Serif", "Tinos", "Times"},
    {"Courier New", "Liberation Mono", "Cousine", "Courier"},
    {"Calibri", "Carlito"},
    {"Cambria", "Caladea"},
    {"Arial Narrow", "Liberation Sans Narrow"},
}};

/// A file a source offers for a face.
struct FaceFile {
  std::string location;
  bool url{false};
  /// What a resource of the view holds; none for a url.
  std::optional<File> file;
  /// How far the file's weight is from the face's.
  std::int32_t distance{0};
};

struct FaceKey {
  bool bold{false};
  bool italic{false};
  auto operator<=>(const FaceKey &) const = default;
};

/// What the file sources offer, by family as written, then by face, then by
/// source.
using Offers =
    std::map<std::string, std::map<FaceKey, std::map<std::size_t, FaceFile>>,
             std::less<>>;

void offer(Offers &offers, std::map<std::string, std::string> &names,
           const std::string &family, const FaceKey key,
           const std::size_t source, const FaceFile &file) {
  // one rule per family, however its sources spell it
  const std::string &name =
      names.try_emplace(util::string::to_lower(family), family).first->second;
  const auto [it, added] = offers[name][key].try_emplace(source, file);
  if (!added && file.distance < it->second.distance) {
    it->second = file;
  }
}

void offer_directory(Offers &offers, std::map<std::string, std::string> &names,
                     const std::string &path, const std::size_t source,
                     const Logger &logger) {
  std::error_code error;
  // the order of a directory is not specified
  std::set<std::filesystem::path> files;
  for (auto it = std::filesystem::recursive_directory_iterator(
           path, std::filesystem::directory_options::skip_permission_denied,
           error);
       !error && it != std::filesystem::recursive_directory_iterator();
       it.increment(error)) {
    if (std::error_code ignored; !it->is_regular_file(ignored)) {
      continue;
    }
    const std::string extension =
        util::string::to_lower(it->path().extension().string());
    if (extension != ".ttf" && extension != ".otf" && extension != ".ttc") {
      continue;
    }
    files.insert(it->path());
  }
  if (error) {
    ODR_WARNING(logger,
                "font source: cannot list " << path << ": " << error.message());
  }
  for (const std::filesystem::path &file : files) {
    std::ifstream in(file, std::ios::binary);
    const std::optional<font::sfnt::FaceName> face =
        font::sfnt::read_face_name(util::stream::read(in));
    if (!face.has_value()) {
      ODR_WARNING(logger, "font source: cannot read " << file.string());
      continue;
    }
    offer(offers, names, face->family, {face->bold, face->italic}, source,
          {.location = file.string(),
           .url = false,
           .file = File::from_disk(file.string()),
           .distance = std::abs(face->weight - (face->bold ? 700 : 400))});
  }
}

std::string css_string(const std::string_view value) {
  std::string result = "'";
  for (const char c : value) {
    // A style element is HTML raw text, even inside a CSS string.
    if (c == '<') {
      result += "\\3c ";
      continue;
    }
    if (c == '\\' || c == '\'') {
      result += '\\';
    }
    if (static_cast<unsigned char>(c) < 0x20) {
      continue;
    }
    result += c;
  }
  return result + "'";
}

/// The names the system may know the face by: its full name, with and
/// without spaces, as Windows, macOS and fontconfig spell it.
std::string local_sources(const std::string &family, const FaceKey key) {
  const char *suffix = key.bold ? (key.italic ? "Bold Italic" : "Bold")
                                : (key.italic ? "Italic" : "");
  std::string postscript;
  for (const char c : family) {
    if (c != ' ') {
      postscript += c;
    }
  }
  std::string compact = suffix;
  std::erase(compact, ' ');
  std::string result;
  if (*suffix == '\0') {
    result = "local(" + css_string(family) + "),local(" +
             css_string(family + " Regular") + "),local(" +
             css_string(postscript + "-Regular") + ")";
  } else {
    result = "local(" + css_string(family + " " + suffix) + "),local(" +
             css_string(postscript + "-" + compact) + ")";
  }
  return result;
}

std::string mime_of(const std::string_view location) {
  const std::string name = util::string::to_lower(location);
  if (name.ends_with(".otf")) {
    return "font/otf";
  }
  if (name.ends_with(".woff2")) {
    return "font/woff2";
  }
  if (name.ends_with(".woff")) {
    return "font/woff";
  }
  return "font/ttf";
}

/// Where the face file is read from: a resource the view links, or its bytes
/// as a data url where the locator gives no place. @p serial tells apart files
/// of one name, as a directory read through has.
std::string face_url(const FaceFile &face, const std::size_t source,
                     const std::size_t serial,
                     const html::WritingState &state) {
  if (face.url || !face.file.has_value()) {
    return face.location;
  }
  const std::string mime = mime_of(face.location);
  const std::string path =
      "fonts/" + std::to_string(source) + "/" + std::to_string(serial) + "/" +
      std::filesystem::path(face.location).filename().string();
  odr::HtmlResource resource = html::HtmlResource::create(
      HtmlResourceType::font, mime, path, path, face.file, false, false, true);
  HtmlResourceLocation location =
      state.config().resource_locator(resource, state.config());
  std::string result;
  if (location.has_value()) {
    result = *location;
  } else {
    std::ostringstream bytes;
    face.file->pipe(bytes);
    result = "data:" + mime + ";base64," +
             crypto::util::base64_encode(std::move(bytes).str());
  }
  state.resources().emplace_back(std::move(resource), std::move(location));
  return result;
}

} // namespace

std::vector<std::string_view>
html::font_stand_ins(const std::string_view family) {
  for (const std::array<std::string_view, 4> &group : metric_families) {
    if (util::string::equals_ignore_case(group[0], family)) {
      std::vector<std::string_view> result;
      for (std::size_t i = 1; i < group.size() && !group[i].empty(); ++i) {
        result.push_back(group[i]);
      }
      return result;
    }
  }
  return {};
}

void html::write_font_faces(const Document &document,
                            const WritingState &state) {
  const std::vector<HtmlFontSource> &sources = state.config().font_sources;
  Offers offers;
  std::map<std::string, std::string> names;
  for (std::size_t i = 0; i < sources.size(); ++i) {
    const HtmlFontSource &source = sources[i];
    switch (source.type()) {
    case HtmlFontSource::Type::directory:
      offer_directory(offers, names, source.path(), i, state.logger());
      break;
    case HtmlFontSource::Type::faces:
      for (const HtmlFontFace &face : source.faces()) {
        offer(offers, names, face.family(),
              {face.weight() == FontWeight::bold,
               face.style() == FontStyle::italic},
              i,
              {.location = face.location(),
               .url = face.is_url(),
               .file = face.is_url()
                           ? std::nullopt
                           : std::optional(File::from_disk(face.location()))});
      }
      break;
    case HtmlFontSource::Type::document:
      for (const abstract::EmbeddedFont &font :
           document.impl()->embedded_fonts()) {
        offer(
            offers, names, font.family,
            {font.weight == FontWeight::bold, font.style == FontStyle::italic},
            i, {.location = font.name, .url = false, .file = File(font.file)});
      }
      break;
    case HtmlFontSource::Type::system:
      break;
    }
  }
  if (offers.empty()) {
    return;
  }

  HtmlWriter &out = state.out();
  out.write_header_style_begin();
  std::size_t serial = 0;
  for (const auto &[family, faces] : offers) {
    for (const auto &[key, files] : faces) {
      std::string src;
      for (std::size_t i = 0; i < sources.size(); ++i) {
        std::string next;
        if (sources[i].type() == HtmlFontSource::Type::system) {
          next = local_sources(family, key);
        } else if (const auto file = files.find(i); file != files.end()) {
          next = "url(" +
                 css_string(face_url(file->second, i, serial++, state)) + ")";
        }
        if (!next.empty()) {
          src += (src.empty() ? "" : ",") + next;
        }
      }
      out.out() << "@font-face{font-family:" << css_string(family)
                << ";font-weight:" << (key.bold ? "bold" : "normal")
                << ";font-style:" << (key.italic ? "italic" : "normal")
                << ";src:" << src << "}";
    }
  }
  out.write_header_style_end();
}

} // namespace odr::internal
