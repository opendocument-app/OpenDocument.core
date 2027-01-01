#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <odr/exceptions.hpp>
#include <odr/logger.hpp>

#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/font/cff_font.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/font/type1_font.hpp>
#include <odr/internal/font/type1_transform.hpp>
#include <odr/internal/pdf/pdf_cmap_parser.hpp>
#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_file_parser.hpp>
#include <odr/internal/pdf/pdf_filter.hpp>
#include <odr/internal/pdf/pdf_image.hpp>
#include <odr/internal/util/stream_util.hpp>

#include <algorithm>
#include <cctype>
#include <istream>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace odr::internal::pdf {

namespace {

/// Embedded font programs by their `/FontFile` key and the digest of their
/// decoded bytes: a file that embeds one program in many font dictionaries
/// reads it once, and the HTML writes it once.
using EmbeddedFonts = std::map<std::pair<std::string_view, std::string>,
                               std::shared_ptr<abstract::Font>>;

struct State {
  State(DocumentParser &parser, Document &document)
      : m_parser(&parser), m_document(&document), m_mark_reader(parser) {}

  DocumentParser &parser() const { return *m_parser; }
  Document &document() const { return *m_document; }

  [[nodiscard]] XObject *find_x_object(const ObjectReference &reference) const {
    const auto it = m_x_objects.find(reference);
    return it != m_x_objects.end() ? it->second : nullptr;
  }
  void cache_x_object(const ObjectReference &reference, XObject *x_object) {
    m_x_objects[reference] = x_object;
  }

  [[nodiscard]] Font *find_font(const ObjectReference &reference) const {
    const auto it = m_fonts.find(reference);
    return it != m_fonts.end() ? it->second : nullptr;
  }
  void cache_font(const ObjectReference &reference, Font *font) {
    m_fonts[reference] = font;
  }

  [[nodiscard]] EmbeddedFonts &embedded_fonts() { return m_embedded_fonts; }
  [[nodiscard]] MarkReader &mark_reader() { return m_mark_reader; }

  [[nodiscard]] Pattern *find_pattern(const ObjectReference &reference) const {
    const auto it = m_patterns.find(reference);
    return it != m_patterns.end() ? it->second : nullptr;
  }
  void cache_pattern(const ObjectReference &reference, Pattern *pattern) {
    m_patterns[reference] = pattern;
  }

  /// Whether the `Pages` node @p reference is the first of its name and not too
  /// deep. The nodes are a tree (ISO 32000-1 7.7.3.2); one that is named twice
  /// makes a loop, or pages that double with each level.
  [[nodiscard]] bool enter_pages(const ObjectReference &reference) {
    constexpr std::size_t max_depth = 256;
    if (m_pages_depth == max_depth || !m_pages.insert(reference).second) {
      return false;
    }
    ++m_pages_depth;
    return true;
  }
  void leave_pages() { --m_pages_depth; }

  /// The `/Annots` arrays and the annotations that did not read.
  [[nodiscard]] const std::vector<ObjectReference> &unread_annotations() const {
    return m_unread_annotations;
  }
  void add_unread_annotation(const ObjectReference &reference) {
    m_unread_annotations.push_back(reference);
  }

private:
  DocumentParser *m_parser{};
  Document *m_document{};

  /// Memoized XObject elements. Registering one *before* parsing its
  /// `/Resources` is what makes a cyclic form reference resolve to the
  /// (still-being-built) element instead of recursing forever; the drawing side
  /// then guards the cycle at render time.
  std::map<ObjectReference, XObject *> m_x_objects;

  /// Memoized Font elements, so a font each page names is parsed once.
  std::map<ObjectReference, Font *> m_fonts;

  EmbeddedFonts m_embedded_fonts;
  MarkReader m_mark_reader;

  /// Memoized Pattern elements; register-before-parse as for `m_x_objects`,
  /// since a tiling pattern's `/Resources` may name patterns (even itself).
  std::map<ObjectReference, Pattern *> m_patterns;

  std::set<ObjectReference> m_pages;
  std::size_t m_pages_depth{0};

  std::vector<ObjectReference> m_unread_annotations;
};

/// RAII counterpart of `State::enter_pages` / `State::leave_pages`.
class PagesScope {
public:
  PagesScope(State &state, const ObjectReference &reference)
      : m_state{&state}, m_entered{state.enter_pages(reference)} {}
  ~PagesScope() {
    if (m_entered) {
      m_state->leave_pages();
    }
  }
  PagesScope(const PagesScope &) = delete;
  PagesScope &operator=(const PagesScope &) = delete;

  [[nodiscard]] bool entered() const { return m_entered; }

private:
  State *m_state;
  bool m_entered;
};

/// Runs @p read. What fails there costs only that, with a warning that @p what
/// does not decode. False where it failed.
template <typename Read>
bool read_part(const DocumentParser &parser, const std::string &what,
               Read &&read) {
  try {
    std::forward<Read>(read)();
    return true;
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const UnauthenticatedReadError &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(parser.logger(),
                "pdf: " << what << " does not decode: " << e.what());
    return false;
  }
}

/// As `read_part`, but a failure first has the file rebuilt, which finds what a
/// wrong cross-reference table hides.
template <typename Read>
void read_part_or_rebuild(const DocumentParser &parser, const std::string &what,
                          Read &&read) {
  if (parser.is_recovered()) {
    read_part(parser, what, std::forward<Read>(read));
  } else {
    std::forward<Read>(read)();
  }
}

bool reads(DocumentParser &parser, const ObjectReference &reference) {
  try {
    return !parser.read_object(reference).object.is_null();
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &) {
    return false;
  }
}

/// Normalize /Rotate to {0, 90, 180, 270}: the spec requires a multiple of 90,
/// but real files carry 360 and negatives.
Integer normalize_rotate(Integer rotate) {
  rotate = ((rotate % 360) + 360) % 360;
  return (rotate / 90) * 90;
}

/// The attributes inherited through the `Pages` tree (ISO 32000-1 7.7.3.3,
/// Table 30). Threaded down the recursion rather than walked back up through
/// `/Parent` — no cycle risk, no re-reads. Each slot holds the nearest
/// ancestor's value, possibly still an indirect reference; null = unset.
struct PageAttributes {
  /// US Letter, the lenience for a page tree that declares no `MediaBox`.
  static constexpr PdfRect default_media_box{0, 0, 612, 792};

  Object resources;
  Object media_box;
  Object crop_box;
  Object rotate;

  /// Overlay this node's own inheritable entries. A present-but-null entry
  /// counts as absent (7.3.9).
  void overlay(const Dictionary &dictionary) {
    const auto take = [&](Object &slot, const std::string &key) {
      if (dictionary.has_value(key)) {
        slot = dictionary[key];
      }
    };
    take(resources, "Resources");
    take(media_box, "MediaBox");
    take(crop_box, "CropBox");
    take(rotate, "Rotate");
  }

  /// Write the resolved box/rotation onto `page` and return its `/Resources`
  /// object for the caller to parse (7.7.3.4). Applies the Table-30 defaults.
  Object resolve_into(Page &page, DocumentParser &parser,
                      const ObjectReference &reference) const {
    if (const std::optional<PdfRect> box = read_rect(parser, media_box);
        box.has_value()) {
      page.media_box = *box;
    } else {
      ODR_WARNING(parser.logger(),
                  "pdf: page " << reference
                               << " has no /MediaBox, defaulting to US Letter");
      page.media_box = default_media_box;
    }
    page.crop_box = read_rect(parser, crop_box).value_or(page.media_box);

    const Object resolved_rotate = parser.resolve_object_copy(rotate);
    page.rotate = resolved_rotate.is_integer()
                      ? normalize_rotate(resolved_rotate.as_integer())
                      : 0;

    if (resources.is_null()) {
      ODR_WARNING(parser.logger(),
                  "pdf: page "
                      << reference
                      << " has no /Resources, using an empty dictionary");
      return Object(Dictionary());
    }
    return resources;
  }
};

/// @p object as a code in `[0, maximum]`; nothing for any other value, which
/// drops only the entry it states, as in pdf.js.
std::optional<std::uint32_t> font_code(const Object &object,
                                       const std::uint32_t maximum) {
  const std::optional<Integer> value = object.as_integer_opt();
  if (!value.has_value() || *value < 0 || *value > maximum) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(*value);
}

/// Parse a simple-font `/Encoding` (ISO 32000-1 9.6.6): a base-encoding name,
/// or a dictionary overlaying `/Differences` onto `/BaseEncoding`, else onto
/// the built-in encoding of @p program, which may be null. `nullopt` for an
/// encoding we cannot represent.
std::optional<Encoding> parse_encoding(DocumentParser &parser,
                                       const Object &encoding_object,
                                       const abstract::Font *program) {
  const Object resolved = parser.resolve_object_copy(encoding_object);

  if (resolved.is_name()) {
    if (const auto base = base_encoding_from_name(resolved.as_name());
        base.has_value()) {
      return Encoding(*base);
    }
    ODR_WARNING(parser.logger(),
                "pdf: unsupported /Encoding name " << resolved.as_name());
    return std::nullopt;
  }

  if (!resolved.is_dictionary()) {
    return std::nullopt;
  }

  const Dictionary &dictionary = resolved.as_dictionary();

  // StandardEncoding fills the codes a built-in encoding leaves out.
  auto base = BaseEncoding::standard;
  bool built_in = program != nullptr;
  if (dictionary.has_key("BaseEncoding")) {
    const Object &base_object = dictionary["BaseEncoding"];
    if (base_object.is_name()) {
      if (const auto named = base_encoding_from_name(base_object.as_name());
          named.has_value()) {
        base = *named;
        built_in = false;
      } else {
        // An explicitly named base we cannot represent: bail out rather than
        // silently translating every byte through the wrong (Standard) table.
        ODR_WARNING(parser.logger(),
                    "pdf: unsupported /BaseEncoding " << base_object.as_name());
        return std::nullopt;
      }
    }
  }

  Encoding encoding(base);
  for (std::uint32_t code = 0; built_in && code <= 0xFF; ++code) {
    const auto byte = static_cast<std::uint8_t>(code);
    if (const std::string_view name = program->encoded_glyph_name(byte);
        !name.empty()) {
      encoding.set_difference(byte, std::string(name));
    }
  }

  if (dictionary.has_key("Differences")) {
    const Object differences =
        parser.resolve_object_copy(dictionary["Differences"]);
    if (differences.is_array()) {
      std::uint32_t code = 0;
      for (const Object &item : differences.as_array()) {
        if (item.is_integer()) {
          // past the byte range, the names that follow have no code
          code = font_code(item, 255).value_or(256);
        } else if (item.is_name() && code <= 0xFF) {
          encoding.set_difference(static_cast<std::uint8_t>(code),
                                  item.as_name());
          ++code;
        }
      }
    }
  }

  return encoding;
}

/// Parse a CIDFont's `/W` array into the `cid -> width` map. Entries are either
/// `c [w1 w2 ...]` (CIDs c, c+1, ... get the listed widths) or `c_first c_last
/// w` (the whole CID range gets `w`) — ISO 32000-1 9.7.4.3.
void parse_cid_widths(const Array &w, Font &font) {
  // ISO 32000-1 Annex C, Table C.1: CIDs are at most 65535.
  constexpr std::uint32_t max_cid = 65535;

  std::size_t i = 0;
  while (i < w.size()) {
    if (!w[i].is_integer()) {
      ++i;
      continue;
    }
    const std::optional<std::uint32_t> first = font_code(w[i], max_cid);
    if (i + 1 < w.size() && w[i + 1].is_array()) {
      if (first.has_value()) {
        const std::uint32_t start = *first;
        const Array &list = w[i + 1].as_array();
        // widths past the CID range are dropped
        const std::size_t count =
            std::min<std::size_t>(list.size(), max_cid - start + 1);
        for (std::size_t j = 0; j < count; ++j) {
          if (list[j].is_real()) {
            font.cid_widths[start + static_cast<std::uint32_t>(j)] =
                list[j].as_real();
          }
        }
      }
      i += 2;
    } else if (i + 2 < w.size() && w[i + 1].is_integer() &&
               w[i + 2].is_real()) {
      const Integer last = w[i + 1].as_integer();
      const double width = w[i + 2].as_real();
      // a reversed range is empty, and one past the CID range is cut there
      if (first.has_value() && last >= *first) {
        const auto end =
            static_cast<std::uint32_t>(std::min<Integer>(last, max_cid));
        for (std::uint32_t c = *first; c <= end; ++c) {
          font.cid_widths[c] = width;
        }
      }
      i += 3;
    } else {
      ++i;
    }
  }
}

/// The `/Matrix` of a form XObject: a 6-element number array `[a b c d e f]`,
/// defaulting to identity when absent or malformed.
util::math::Transform2D parse_matrix(DocumentParser &parser, Object object) {
  parser.resolve_object(object);
  if (!object.is_array()) {
    return {};
  }
  const Array &array = object.as_array();
  if (array.size() != 6) {
    return {};
  }
  return {array[0].as_real(), array[1].as_real(), array[2].as_real(),
          array[3].as_real(), array[4].as_real(), array[5].as_real()};
}

/// Load a `/FontDescriptor`'s embedded program as an `abstract::Font`:
/// `/FontFile2` -> `SfntFont`, `/FontFile3` -> `SfntFont` or bare `CffFont` by
/// its magic, `/FontFile` (Type1) -> CFF via `type1::to_cff` so it reuses the
/// CFF path. A malformed program is logged and leaves `embedded_font` null, so
/// the font still renders through the substitute path.
void load_embedded_font(DocumentParser &parser, const Dictionary &descriptor,
                        EmbeddedFonts &embedded_fonts, Font &font) {
  // Both the simple- and composite-font paths route their descriptor through
  // here, so this is the one place that sees every `/Ascent`.
  if (descriptor.has_key("Ascent")) {
    const Object ascent = parser.resolve_object_copy(descriptor["Ascent"]);
    if (ascent.is_real()) {
      font.descriptor_ascent = ascent.as_real() / 1000.0;
    }
  }
  try {
    std::string_view key;
    for (const std::string_view candidate :
         {"FontFile2", "FontFile3", "FontFile"}) {
      if (descriptor.get(std::string(candidate)).is_reference()) {
        key = candidate;
        break;
      }
    }
    if (key.empty()) {
      return;
    }
    std::string data = parser.read_decoded_stream(
        descriptor.get(std::string(key)).as_reference());
    std::pair<std::string_view, std::string> program_key{
        key, crypto::util::sha256(data)};
    if (const auto it = embedded_fonts.find(program_key);
        it != embedded_fonts.end()) {
      font.embedded_font = it->second;
      return;
    }
    std::shared_ptr<abstract::Font> program;
    if (key == "FontFile2") {
      program = std::make_shared<font::sfnt::SfntFont>(std::move(data));
    } else if (key == "FontFile3") {
      // The program may be a full SFNT (`/Subtype /OpenType`) or a bare CFF
      // (`Type1C` / `CIDFontType0C`); dispatch on the magic.
      if (font::sfnt::SfntFont::is_sfnt(data)) {
        program = std::make_shared<font::sfnt::SfntFont>(std::move(data));
      } else {
        program = std::make_shared<font::cff::CffFont>(std::move(data));
      }
    } else {
      // Type1 (`/FontFile`): translate the font to a CFF, then read it as a
      // CffFont so the whole CFF path (re-encode / wrap / reverse map) applies.
      const font::type1::Type1Font type1_font(data);
      program = std::make_shared<font::cff::CffFont>(
          font::type1::to_cff(type1_font), type1_font.encoding());
    }
    font.embedded_font = program;
    embedded_fonts.emplace(std::move(program_key), std::move(program));
  } catch (const std::exception &e) {
    ODR_WARNING(parser.logger(),
                "pdf: failed to read embedded font: " << e.what());
  }
}

/// Parse a simple font's `/FirstChar`, `/Widths` and `/FontDescriptor`
/// `/MissingWidth` glyph metrics (ISO 32000-1 9.2.4).
void parse_simple_font_widths(DocumentParser &parser,
                              const Dictionary &dictionary,
                              EmbeddedFonts &embedded_fonts, Font &font) {
  // a `/FirstChar` no byte code reaches leaves `/Widths` unused
  bool widths_apply = true;
  if (dictionary.has_key("FirstChar")) {
    const Object first = parser.resolve_object_copy(dictionary["FirstChar"]);
    if (first.is_integer()) {
      const std::optional<std::uint32_t> code = font_code(first, 255);
      font.first_char = code.value_or(0);
      widths_apply = code.has_value();
    }
  }
  if (widths_apply && dictionary.has_key("Widths")) {
    const Object widths = parser.resolve_object_copy(dictionary["Widths"]);
    if (widths.is_array()) {
      for (const Object &width : widths.as_array()) {
        font.widths.push_back(width.is_real() ? width.as_real() : 0.0);
      }
    }
  }
  if (dictionary.has_key("FontDescriptor")) {
    const Object descriptor =
        parser.resolve_object_copy(dictionary["FontDescriptor"]);
    if (descriptor.is_dictionary()) {
      const Dictionary &descriptor_dictionary = descriptor.as_dictionary();
      if (descriptor_dictionary.has_key("MissingWidth")) {
        const Object missing =
            parser.resolve_object_copy(descriptor_dictionary["MissingWidth"]);
        if (missing.is_real()) {
          font.missing_width = missing.as_real();
        }
      }
      load_embedded_font(parser, descriptor_dictionary, embedded_fonts, font);
    }
  }
}

/// Resolve a substitute for a non-embedded simple font (`/FontFile*` absent or
/// unreadable) from its `/BaseFont` name and `/FontDescriptor` hints. Leaves
/// `font.substitute` unset when a font program is embedded (it renders its own
/// glyphs) — so a font whose descriptor failed to load still gets a substitute.
void resolve_font_substitute(DocumentParser &parser,
                             const Dictionary &dictionary, Font &font) {
  if (font.embedded_font != nullptr) {
    return;
  }

  std::string base_font;
  if (dictionary.get("BaseFont").is_name()) {
    base_font = dictionary["BaseFont"].as_name();
  }

  std::uint32_t flags = 0;
  std::int32_t font_weight = 0;
  double italic_angle = 0;
  if (dictionary.has_key("FontDescriptor")) {
    const Object descriptor =
        parser.resolve_object_copy(dictionary["FontDescriptor"]);
    if (descriptor.is_dictionary()) {
      const Dictionary &d = descriptor.as_dictionary();
      if (const auto v =
              parser.resolve_object_copy(d.get("Flags")).as_integer_opt();
          v.has_value()) {
        flags = static_cast<std::uint32_t>(*v);
      }
      if (const auto v =
              parser.resolve_object_copy(d.get("FontWeight")).as_integer_opt();
          v.has_value()) {
        font_weight = static_cast<std::int32_t>(*v);
      }
      const Object angle = parser.resolve_object_copy(d.get("ItalicAngle"));
      if (angle.is_real()) {
        italic_angle = angle.as_real();
      }
    }
  }

  font.substitute =
      pdf::resolve_font_substitute(base_font, flags, font_weight, italic_angle);
  // A substitute with standard-14 metrics can supply the baseline shift the
  // HTML layer needs when the descriptor declared no `/Ascent`.
  if (!font.descriptor_ascent.has_value() &&
      font.substitute->metrics.has_value()) {
    font.descriptor_ascent = afm_ascender(*font.substitute->metrics);
  }
}

/// Parse a composite CIDFont's `/CIDToGIDMap` (ISO 32000-1 9.7.4.3): a stream
/// of big-endian `uint16` GIDs indexed by CID, or the name `Identity`. Leaves
/// `font.cid_to_gid` empty for `Identity` (so `glyph_for_code` uses `GID =
/// CID`).
void parse_cid_to_gid_map(DocumentParser &parser, const Object &map,
                          Font &font) {
  if (!map.is_reference()) {
    return; // name `/Identity` (or absent): Identity mapping
  }
  try {
    const std::string data = parser.read_decoded_stream(map.as_reference());
    font.cid_to_gid.reserve(data.size() / 2);
    for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
      font.cid_to_gid.push_back(static_cast<std::uint16_t>(
          (static_cast<unsigned char>(data[i]) << 8) |
          static_cast<unsigned char>(data[i + 1])));
    }
  } catch (const std::exception &e) {
    ODR_WARNING(parser.logger(),
                "pdf: failed to read /CIDToGIDMap: " << e.what());
  }
}

/// Parse a composite (Type0) font: its `/Encoding` and the widths, embedded
/// program and `/CIDSystemInfo` of its one descendant CIDFont.
void parse_composite_font(DocumentParser &parser, const Dictionary &dictionary,
                          EmbeddedFonts &embedded_fonts, Font &font) {
  font.composite = true;

  // A predefined CMap name drives `Font::to_unicode`; an embedded stream is
  // parsed into a code -> CID CMap so `codes()` yields the right CIDs for a
  // mixed-width encoding (ISO 32000-1 9.7.5.3).
  if (dictionary.has_key("Encoding")) {
    const Object encoding = parser.resolve_object_copy(dictionary["Encoding"]);
    if (encoding.is_name()) {
      font.cid_encoding_name = encoding.as_name();
    } else if (dictionary["Encoding"].is_reference()) {
      try {
        const std::string stream =
            parser.read_decoded_stream(dictionary["Encoding"].as_reference());
        util::stream::ViewStream ss(stream);
        CMapParser cmap_parser(ss, parser.logger());
        font.cid_encoding = cmap_parser.parse_cmap();
      } catch (const std::exception &e) {
        ODR_WARNING(
            parser.logger(),
            "pdf: failed to read composite /Encoding CMap: " << e.what());
      }
    }
  }

  if (!dictionary.has_key("DescendantFonts")) {
    return;
  }
  const Object descendants =
      parser.resolve_object_copy(dictionary["DescendantFonts"]);
  if (!descendants.is_array() || descendants.as_array().empty()) {
    return;
  }

  const Object cid_font = parser.resolve_object_copy(descendants.as_array()[0]);
  if (!cid_font.is_dictionary()) {
    return;
  }
  const Dictionary &cid_font_dictionary = cid_font.as_dictionary();

  if (cid_font_dictionary.has_key("DW")) {
    const Object dw = parser.resolve_object_copy(cid_font_dictionary["DW"]);
    if (dw.is_real()) {
      font.cid_default_width = dw.as_real();
    }
  }
  if (cid_font_dictionary.has_key("W")) {
    Object w = parser.resolve_object_copy(cid_font_dictionary["W"]);
    if (w.is_array()) {
      // a width list may be an indirect object of its own
      for (Object &item : w.as_array()) {
        parser.resolve_object(item);
      }
      parse_cid_widths(w.as_array(), font);
    }
  }

  // The embedded font and CID -> GID mapping live on the descendant CIDFont
  // (the CIDFontType2 case; CIDFontType0/CFF is not yet read).
  if (cid_font_dictionary.has_key("FontDescriptor")) {
    const Object descriptor =
        parser.resolve_object_copy(cid_font_dictionary["FontDescriptor"]);
    if (descriptor.is_dictionary()) {
      load_embedded_font(parser, descriptor.as_dictionary(), embedded_fonts,
                         font);
    }
  }
  if (cid_font_dictionary.has_key("CIDToGIDMap")) {
    parse_cid_to_gid_map(parser, cid_font_dictionary["CIDToGIDMap"], font);
  }

  if (!cid_font_dictionary.has_key("CIDSystemInfo")) {
    return;
  }

  const Object system_info =
      parser.resolve_object_copy(cid_font_dictionary["CIDSystemInfo"]);
  if (!system_info.is_dictionary()) {
    return;
  }
  const Dictionary &system_info_dictionary = system_info.as_dictionary();
  if (system_info_dictionary.get("Registry").is_string()) {
    font.cid_registry = system_info_dictionary["Registry"].as_string();
  }
  if (system_info_dictionary.get("Ordering").is_string()) {
    font.cid_ordering = system_info_dictionary["Ordering"].as_string();
  }
}

Resources *parse_resources(State &state, const Object &object);

/// Parse the Type3-specific parts of a font (ISO 32000-1 9.6.5): `/FontMatrix`,
/// the `/CharProcs` streams and their `/Resources`. `/FirstChar`, `/Widths` and
/// `/Encoding` are parsed by the caller, as for any simple font.
void parse_type3_font(State &state, const Dictionary &dictionary, Font &font) {
  DocumentParser &parser = state.parser();
  Type3Data type3;

  if (dictionary.has_key("FontMatrix")) {
    type3.font_matrix = parse_matrix(parser, dictionary["FontMatrix"]);
  }

  if (dictionary.has_key("CharProcs")) {
    const Object char_procs =
        parser.resolve_object_copy(dictionary["CharProcs"]);
    if (char_procs.is_dictionary()) {
      for (const auto &[name, proc] : char_procs.as_dictionary()) {
        if (!proc.is_reference()) {
          continue;
        }
        try {
          type3.char_procs.emplace(
              name, parser.read_decoded_stream(proc.as_reference()));
        } catch (const std::exception &e) {
          ODR_WARNING(parser.logger(), "pdf: failed to read Type3 char proc '"
                                           << name << "': " << e.what());
        }
      }
    }
  }

  if (dictionary.has_key("Resources")) {
    const Object resources =
        parser.resolve_object_copy(dictionary["Resources"]);
    if (resources.is_dictionary()) {
      type3.resources = parse_resources(state, resources);
    }
  }

  font.type3 = std::move(type3);
}

/// Parse a font dictionary onto `font` — everything but the identity and
/// memoization, which only the indirect form has.
void parse_font_dictionary(State &state, const Dictionary &dictionary,
                           Font &font) {
  DocumentParser &parser = state.parser();

  font.object = Object(dictionary);

  const bool is_type0 = dictionary.get("Subtype").is_name() &&
                        dictionary["Subtype"].as_name() == "Type0";
  const bool is_type3 = dictionary.get("Subtype").is_name() &&
                        dictionary["Subtype"].as_name() == "Type3";

  // `/ToUnicode` is a stream, hence always an indirect reference (ISO 32000-1
  // 7.3.8); anything else (`null`, a name) carries no CMap.
  if (const Object &to_unicode = dictionary.get("ToUnicode");
      to_unicode.is_reference()) {
    const IndirectObject object = parser.read_object(to_unicode.as_reference());
    if (object.has_stream) {
      read_part(parser, "/ToUnicode " + to_unicode.as_reference().to_string(),
                [&] {
                  const std::string stream = parser.read_decoded_stream(object);
                  util::stream::ViewStream ss(stream);
                  CMapParser cmap_parser(ss, parser.logger());
                  font.cmap = cmap_parser.parse_cmap();
                });
    }
  }

  if (is_type0) {
    // Composite (Type0) font: the `/Encoding` is a code -> CID CMap, not a
    // simple-font glyph-name encoding, so it must not go through
    // `parse_encoding`. Extraction relies on `/ToUnicode` (parsed above).
    parse_composite_font(parser, dictionary, state.embedded_fonts(), font);
  } else {
    parse_simple_font_widths(parser, dictionary, state.embedded_fonts(), font);
    if (dictionary.has_key("Encoding")) {
      // Simple-font `/Encoding`: a base-encoding name, or a dictionary with
      // `/BaseEncoding` + `/Differences`. The text-extraction fallback for
      // fonts without a `ToUnicode` CMap. Type3 fonts map codes to their
      // `/CharProcs` glyph names through the same `/Differences` mechanism.
      font.encoding = parse_encoding(parser, dictionary["Encoding"],
                                     font.embedded_font.get());
    }
    if (is_type3) {
      // Type3 glyphs are drawn by their char procs, not substituted; the
      // widths parsed above are in glyph space (scaled by `/FontMatrix`).
      parse_type3_font(state, dictionary, font);
    } else {
      // Non-embedded simple fonts render in a substitute family with AFM
      // widths.
      resolve_font_substitute(parser, dictionary, font);
    }
  }
}

Font *parse_font(State &state, const ObjectReference &reference) {
  // Shared fonts are parsed once; every page referencing the same font object
  // resolves to the one element so the HTML writer inlines it a single time.
  if (Font *cached = state.find_font(reference); cached != nullptr) {
    return cached;
  }

  DocumentParser &parser = state.parser();

  IndirectObject object = parser.read_object(reference);
  if (!object.object.is_dictionary()) {
    ODR_WARNING(parser.logger(),
                "pdf: font " << reference << " is not a dictionary");
    return nullptr;
  }

  Font *font = state.document().create_element<Font>();
  state.cache_font(reference, font);
  font->object_reference = reference;
  parse_font_dictionary(state, object.object.as_dictionary(), *font);

  return font;
}

/// A `/Font` resource entry (ISO 32000-1 7.8.3). Normally an indirect
/// reference, so the element is shared; a direct font dictionary is legal too
/// and is parsed in place, unshared. Null for anything else.
Font *parse_font(State &state, const Object &object) {
  if (object.is_reference()) {
    return parse_font(state, object.as_reference());
  }
  if (!object.is_dictionary()) {
    return nullptr;
  }
  Font *font = state.document().create_element<Font>();
  parse_font_dictionary(state, object.as_dictionary(), *font);
  return font;
}

Element *parse_page_or_pages(State &state, const Object &kid, Pages *parent,
                             const PageAttributes &inherited);

// parse_resources and parse_x_object are mutually recursive: a form XObject
// carries its own /Resources, which may list further XObjects (possibly back to
// an enclosing form). The parser's XObject cache breaks such cycles by handing
// back the in-progress element, so the in-memory graph mirrors the file.
Resources *parse_resources(State &state, const Object &object);

/// A `ColorSpaceContext` whose `named` resolver looks a base/alternate space up
/// in `resources`' (being-built) `/ColorSpace` table; a bare parser context
/// (no `named` resolver) when `resources` is null.
ColorSpaceContext make_color_space_context(DocumentParser &parser,
                                           const Resources *resources);

/// Read an integer image-dictionary entry (e.g. `/Width`), resolving an
/// indirect reference, defaulting to `fallback`.
std::int32_t image_int(DocumentParser &parser, const Dictionary &dictionary,
                       const std::string &key, const std::int32_t fallback) {
  // an invalid value reads as 0, which the image checks then skip
  return image_integer(parser.resolve_object_copy(dictionary.get(key)),
                       fallback)
      .value_or(0);
}

/// The `/Decode` array of an image dictionary as doubles ([] when absent).
std::vector<double> image_decode(DocumentParser &parser,
                                 const Dictionary &dictionary) {
  return parser.resolve_object_copy(dictionary.get("Decode")).as_reals();
}

/// Bind the parser-backed `resolve`/`load_stream` hooks shared by every typed
/// context (`ColorSpaceContext`, `FunctionContext`, `ShadingContext`): each
/// dereferences an object and decodes a stream's bytes through `parser`.
template <typename Context>
void bind_parser_io(Context &context, DocumentParser &parser) {
  context.resolve = [&parser](const Object &object) {
    return parser.resolve_object_copy(object);
  };
  context.load_stream = [&parser](const Object &object) {
    return object.is_reference()
               ? parser.read_decoded_stream(object.as_reference())
               : std::string{};
  };
}

/// The `/JBIG2Globals` stream a `JBIG2Decode` filter names (ISO 32000-1
/// 7.4.7). One we cannot read leaves the bytes empty: the decoder then fails
/// and the image is skipped, rather than the document.
DecodeOptions jbig2_decode_options(DocumentParser &parser,
                                   const Object &decode_parms) {
  DecodeOptions options;
  const auto take = [&](const Object &parms) {
    const Object resolved = parser.resolve_object_copy(parms);
    if (!resolved.is_dictionary()) {
      return;
    }
    const Dictionary &dictionary = resolved.as_dictionary();
    if (!dictionary.has_key("JBIG2Globals")) {
      return;
    }
    const Object &globals = dictionary["JBIG2Globals"];
    if (!globals.is_reference()) {
      return;
    }
    try {
      options.jbig2_globals =
          parser.read_decoded_stream(globals.as_reference());
    } catch (const std::exception &) {
      options.jbig2_globals.clear();
    }
  };

  const Object resolved = parser.resolve_object_copy(decode_parms);
  if (resolved.is_array()) {
    for (const Object &entry : resolved.as_array()) {
      take(entry);
    }
  } else {
    take(resolved);
  }
  return options;
}

/// Resolve a `/SMask` or stencil `/Mask` sub-image into a base-sized alpha
/// plane (ISO 32000-1 11.6.5.2 / 8.9.6.3). Empty when `mask` is not a stream
/// reference or its codec is undecodable, leaving the base image opaque.
std::vector<std::uint8_t> resolve_mask_alpha(DocumentParser &parser,
                                             const Object &mask,
                                             const std::int32_t base_width,
                                             const std::int32_t base_height,
                                             const bool stencil) {
  if (!mask.is_reference()) {
    return {};
  }
  const IndirectObject &object = parser.read_object(mask.as_reference());
  if (!object.object.is_dictionary()) {
    return {};
  }
  const Dictionary &dictionary = object.object.as_dictionary();
  Object filter;
  if (dictionary.has_key("Filter")) {
    filter = parser.deep_resolve_object_copy(dictionary["Filter"]);
  }
  Object decode_parms;
  if (dictionary.has_key("DecodeParms")) {
    decode_parms = parser.deep_resolve_object_copy(dictionary["DecodeParms"]);
  }
  DecodeResult result =
      decode(filter, decode_parms, parser.read_object_stream(object),
             jbig2_decode_options(parser, dictionary.get("DecodeParms")),
             parser.logger());
  if (result.stopped_at_filter.has_value()) {
    return {}; // an image codec past its decoder's reach
  }
  return decode_mask_alpha(
      result.data, image_int(parser, dictionary, "Width", 0),
      image_int(parser, dictionary, "Height", 0),
      image_int(parser, dictionary, "BitsPerComponent", stencil ? 1 : 8),
      image_decode(parser, dictionary), stencil, base_width, base_height);
}

/// Decode an `/ImageMask true` stencil (ISO 32000-1 8.9.6.2).
/// Only decoded, not coloured: the fill colour is known only at `Do` time. An
/// undecodable codec leaves `stencil_mask` false, so `Do` skips it.
ImageContent decode_stencil_mask(DocumentParser &parser,
                                 const Dictionary &dictionary,
                                 const IndirectObject &object) {
  if (image_int(parser, dictionary, "BitsPerComponent", 1) != 1) {
    return {}; // a stencil mask has one bit per sample (8.9.6.2)
  }
  Object filter;
  if (dictionary.has_key("Filter")) {
    filter = parser.deep_resolve_object_copy(dictionary["Filter"]);
  }
  Object decode_parms;
  if (dictionary.has_key("DecodeParms")) {
    decode_parms = parser.deep_resolve_object_copy(dictionary["DecodeParms"]);
  }
  DecodeResult result =
      decode(filter, decode_parms, parser.read_object_stream(object),
             jbig2_decode_options(parser, dictionary.get("DecodeParms")),
             parser.logger());
  if (result.stopped_at_filter.has_value()) {
    return {}; // an image codec past its decoder's reach
  }
  const std::int32_t width = image_int(parser, dictionary, "Width", 0);
  const std::int32_t height = image_int(parser, dictionary, "Height", 0);
  if (width <= 0 || height <= 0) {
    return {};
  }
  ImageContent content;
  content.stencil_mask = true;
  content.stencil_samples = std::move(result.data);
  content.stencil_width = width;
  content.stencil_height = height;
  content.stencil_decode = image_decode(parser, dictionary);
  return content;
}

/// Builds image bytes: JPEG passthrough or PNG/RGBA (ISO 32000-1 8.9).
/// Resolves named colours through resources; unsupported images return no
/// bytes. A JPEG keeps its alpha apart and drops a colour key.
ImageContent decode_image_data(DocumentParser &parser,
                               const Dictionary &dictionary,
                               const IndirectObject &object,
                               const Resources *resources) {
  Object filter;
  if (dictionary.has_key("Filter")) {
    filter = parser.deep_resolve_object_copy(dictionary["Filter"]);
  }
  Object decode_parms;
  if (dictionary.has_key("DecodeParms")) {
    decode_parms = parser.deep_resolve_object_copy(dictionary["DecodeParms"]);
  }

  // Resolve the raster parameters (a JPEG pass-through ignores them). The
  // colour space resolves device spaces, inline Indexed/ICCBased arrays, and —
  // via `resources` — a bare `/CS…` name into the enclosing `/ColorSpace`
  // table.
  std::shared_ptr<ColorSpaceDef> color_space;
  if (dictionary.has_value("ColorSpace")) {
    ColorSpaceContext context = make_color_space_context(parser, resources);
    color_space = parse_color_space(dictionary.get("ColorSpace"), context);
  }
  const std::int32_t width = image_int(parser, dictionary, "Width", 0);
  const std::int32_t height = image_int(parser, dictionary, "Height", 0);
  const std::int32_t bits_per_component =
      image_int(parser, dictionary, "BitsPerComponent", 8);
  const std::vector<double> decode_array = image_decode(parser, dictionary);

  // Transparency (8.9.6 / 11.6.5.2): a `/SMask` (alpha) takes precedence over a
  // `/Mask`, which is either a stencil sub-image (a reference) or a colour-key
  // array. Each resolves to a base-sized alpha plane or a colour-key range,
  // which `encode_image` composites into an RGBA PNG on the raster path.
  std::vector<std::uint8_t> alpha;
  std::vector<double> color_key;
  if (dictionary.has_value("SMask")) {
    alpha = resolve_mask_alpha(parser, dictionary["SMask"], width, height,
                               /*stencil=*/false);
  }
  if (alpha.empty() && dictionary.has_value("Mask")) {
    const Object mask = parser.resolve_object_copy(dictionary["Mask"]);
    if (mask.is_array()) {
      color_key = mask.as_reals();
    } else if (dictionary["Mask"].is_reference()) {
      alpha = resolve_mask_alpha(parser, dictionary["Mask"], width, height,
                                 /*stencil=*/true);
    }
  }

  // A JPX codestream may carry its own opacity; `/SMaskInData` says whether it
  // counts (8.9.5.4).
  const std::int32_t smask_in_data =
      image_int(parser, dictionary, "SMaskInData", 0);

  ImageContent content;
  if (std::optional<EncodedImage> encoded = encode_image(
          parser.read_object_stream(object), filter, decode_parms, width,
          height, bits_per_component, color_space.get(), decode_array, alpha,
          color_key, smask_in_data,
          jbig2_decode_options(parser, dictionary.get("DecodeParms")),
          parser.logger());
      encoded.has_value()) {
    content.data = std::move(encoded->data);
    content.mime = std::move(encoded->mime);
    content.alpha = std::move(encoded->alpha_png);
  }
  return content;
}

/// A content stream's decoded bytes; empty, with a warning, if it does not
/// decode, so only that stream is left out.
std::string read_content_stream(DocumentParser &parser,
                                const ObjectReference &reference) {
  std::string result;
  read_part(parser, "content stream " + reference.to_string(),
            [&] { result = parser.read_decoded_stream(reference); });
  return result;
}

XObject *parse_x_object(State &state, const ObjectReference &reference,
                        const Resources *resources) {
  DocumentParser &parser = state.parser();
  Document &document = state.document();

  // Shared XObjects are parsed once; a cyclic form reference resolves to the
  // existing (possibly still-being-built) element instead of recursing.
  if (XObject *cached = state.find_x_object(reference); cached != nullptr) {
    return cached;
  }

  IndirectObject object = parser.read_object(reference);
  if (!object.object.is_dictionary()) {
    ODR_WARNING(parser.logger(),
                "pdf: XObject " << reference << " is not a dictionary");
    return nullptr;
  }
  const Dictionary &dictionary = object.object.as_dictionary();

  auto *x_object = document.create_element<XObject>();
  // Register before parsing /Resources so a cycle back to this form resolves
  // here rather than recursing forever.
  state.cache_x_object(reference, x_object);

  x_object->object_reference = reference;
  x_object->object = Object(dictionary);

  // without a stream there is nothing to paint, as for a direct XObject
  if (!object.has_stream) {
    ODR_WARNING(parser.logger(),
                "pdf: XObject " << reference << " has no stream");
    return x_object;
  }

  const std::string subtype = dictionary.get("Subtype").is_name()
                                  ? dictionary["Subtype"].as_name()
                                  : "";
  if (subtype == "Image") {
    x_object->subtype = XObject::Subtype::image;
    // decoded when it is drawn: a scan carries one image per page
    x_object->decode_image = [parser = &parser, reference, resources] {
      ImageContent content;
      // an image that does not decode is left out, not the page
      read_part(*parser, "image " + reference.to_string(), [&] {
        const IndirectObject &object = parser->read_object(reference);
        const Dictionary &dictionary = object.object.as_dictionary();
        content =
            dictionary.get("ImageMask").as_bool_opt().value_or(false)
                ? decode_stencil_mask(*parser, dictionary, object)
                : decode_image_data(*parser, dictionary, object, resources);
      });
      return content;
    };
    return x_object;
  }
  if (subtype != "Form") {
    // Unknown subtype: keep the element but leave it inexecutable.
    return x_object;
  }

  x_object->subtype = XObject::Subtype::form;
  if (dictionary.has_value("Matrix")) {
    x_object->matrix = parse_matrix(parser, dictionary["Matrix"]);
  }
  if (const std::optional<PdfRect> box =
          read_rect(parser, dictionary.get("BBox"));
      box.has_value()) {
    x_object->bbox = std::array<double, 4>{box->x1, box->y1, box->x2, box->y2};
  }
  // A transparency group (`/Group` with `/S /Transparency`): the extractor
  // applies an active soft mask / constant alpha to the group as a unit.
  if (dictionary.has_value("Group")) {
    const Object group = parser.resolve_object_copy(dictionary["Group"]);
    if (group.is_dictionary()) {
      const Object subtype =
          parser.resolve_object_copy(group.as_dictionary().get("S"));
      x_object->transparency_group =
          subtype.is_name() && subtype.as_name() == "Transparency";
    }
  }
  // Read the content eagerly so text extraction needs no parser handle.
  x_object->content = read_content_stream(parser, reference);

  if (dictionary.has_key("Resources")) {
    x_object->resources = parse_resources(state, dictionary["Resources"]);
  }

  return x_object;
}

/// An `/XObject` resource entry (ISO 32000-1 8.8). An XObject is a stream and
/// streams are always indirect (7.3.8), so a direct value carries no content:
/// keep its dictionary inspectable but leave the element inexecutable rather
/// than failing the document. Null for anything but a reference or dictionary.
XObject *parse_x_object(State &state, const Object &object,
                        const Resources *resources) {
  if (object.is_reference()) {
    return parse_x_object(state, object.as_reference(), resources);
  }
  if (!object.is_dictionary()) {
    return nullptr;
  }
  auto *x_object = state.document().create_element<XObject>();
  x_object->object = object;
  return x_object;
}

/// A `ColorSpaceContext` over the parser, resolving a base/alternate space
/// named by name against the (being-built) `/ColorSpace` table of `resources`.
ColorSpaceContext make_color_space_context(DocumentParser &parser,
                                           const Resources *resources) {
  ColorSpaceContext context;
  bind_parser_io(context, parser);
  if (resources != nullptr) {
    context.named =
        [resources](const std::string &name,
                    std::uint32_t) -> std::shared_ptr<ColorSpaceDef> {
      const auto it = resources->color_space.find(name);
      return it != resources->color_space.end() ? it->second : nullptr;
    };
  }
  return context;
}

/// Parse a `/Shading` dictionary into a resolved `Shading` (its tint function
/// sampled into colour stops). `resources` supplies named colour spaces.
std::shared_ptr<Shading> parse_shading_resource(State &state,
                                                const Object &object,
                                                const Resources *resources) {
  DocumentParser &parser = state.parser();
  ShadingContext context;
  bind_parser_io(context, parser);
  return parse_shading(object, context,
                       make_color_space_context(parser, resources));
}

/// Parse a `/Pattern` entry. A shading pattern (`/PatternType 2`) resolves its
/// `/Shading`; a tiling pattern (`/PatternType 1`) is a stream whose content,
/// `/Resources`, `/BBox`, `/XStep`/`/YStep` and `/PaintType` describe the tile.
/// `/Matrix` is taken either way.
Pattern *parse_pattern(State &state, const ObjectReference &reference,
                       const Resources *resources) {
  DocumentParser &parser = state.parser();
  Document &document = state.document();

  // Shared patterns are parsed once; a cycle through a tiling pattern's own
  // `/Resources` resolves to the existing element instead of recursing.
  if (Pattern *cached = state.find_pattern(reference); cached != nullptr) {
    return cached;
  }

  auto *pattern = document.create_element<Pattern>();
  // Register before parsing `/Resources` so a cycle back here resolves to this
  // element rather than recursing forever.
  state.cache_pattern(reference, pattern);

  IndirectObject object = parser.read_object(reference);
  if (!object.object.is_dictionary()) {
    return pattern;
  }
  const Dictionary &dictionary = object.object.as_dictionary();
  pattern->object_reference = reference;
  pattern->object = Object(dictionary);

  if (dictionary.has_value("Matrix")) {
    pattern->matrix = parse_matrix(parser, dictionary["Matrix"]);
  }
  const auto pattern_type = static_cast<std::int32_t>(
      parser.resolve_object_copy(dictionary.get("PatternType"))
          .as_integer_opt()
          .value_or(0));
  if (pattern_type == 2) {
    pattern->type = Pattern::Type::shading;
    pattern->shading =
        parse_shading_resource(state, dictionary.get("Shading"), resources);
  } else if (pattern_type == 1) {
    pattern->type = Pattern::Type::tiling;
    pattern->paint_type = static_cast<std::int32_t>(
        parser.resolve_object_copy(dictionary.get("PaintType"))
            .as_integer_opt()
            .value_or(1));
    pattern->x_step = parser.resolve_object_copy(dictionary.get("XStep"))
                          .as_real_opt()
                          .value_or(0);
    pattern->y_step = parser.resolve_object_copy(dictionary.get("YStep"))
                          .as_real_opt()
                          .value_or(0);
    if (dictionary.has_value("BBox")) {
      const Array box =
          parser.resolve_object_copy(dictionary["BBox"]).as_array();
      if (box.size() == 4) {
        pattern->bbox = {box[0].as_real(), box[1].as_real(), box[2].as_real(),
                         box[3].as_real()};
      }
    }
    if (object.has_stream) {
      read_part(parser, "tiling pattern " + reference.to_string(),
                [&] { pattern->content = parser.read_decoded_stream(object); });
    }
    if (dictionary.has_value("Resources")) {
      pattern->resources = parse_resources(state, dictionary["Resources"]);
    }
  }
  return pattern;
}

/// Resolve an `/ExtGState` `/SMask` dictionary into a `SoftMaskDef` (ISO
/// 32000-1 11.6.5.2). Null when `/G` is missing or not a form, which `gs` reads
/// as "no mask". `/SMask /None` never reaches here — it is not a dictionary.
std::shared_ptr<SoftMaskDef> parse_soft_mask(State &state,
                                             const Dictionary &dictionary) {
  DocumentParser &parser = state.parser();
  if (!dictionary.has_value("G") || !dictionary["G"].is_reference()) {
    return nullptr;
  }
  // The `/G` group is a form XObject carrying its own `/Resources`; any image
  // inside it resolves its colour space against that, so no enclosing table.
  XObject *group =
      parse_x_object(state, dictionary["G"].as_reference(), nullptr);
  if (group == nullptr || group->subtype != XObject::Subtype::form) {
    return nullptr;
  }
  auto def = std::make_shared<SoftMaskDef>();
  def->group = group;
  const Object s = parser.resolve_object_copy(dictionary.get("S"));
  def->type = s.is_name() && s.as_name() == "Alpha"
                  ? SoftMaskDef::Type::alpha
                  : SoftMaskDef::Type::luminosity;
  if (dictionary.has_value("BC")) {
    def->backdrop = parser.resolve_object_copy(dictionary["BC"]).as_reals();
  }
  return def;
}

Resources *parse_resources(State &state, const Object &object) {
  DocumentParser &parser = state.parser();
  Document &document = state.document();

  auto *resources = document.create_element<Resources>();

  // a resource table of the wrong type is read as empty, as in pdf.js
  const auto table = [&](const Object &value) {
    Object resolved = parser.resolve_object_copy(value);
    if (resolved.is_dictionary()) {
      return std::move(resolved).as_dictionary();
    }
    if (!resolved.is_null()) {
      ODR_WARNING(parser.logger(), "pdf: a resource table is no dictionary");
    }
    return Dictionary();
  };

  const Dictionary dictionary = table(object);

  resources->object = Object(dictionary);

  if (dictionary.has_value("Font")) {
    const Dictionary font_table = table(dictionary["Font"]);
    for (const auto &[key, value] : font_table) {
      if (Font *font = parse_font(state, value); font != nullptr) {
        resources->font[key] = font;
      }
    }
  }

  // `/ColorSpace` is parsed before `/XObject`, `/Shading` and `/Pattern` so a
  // named colour space any of them reference (an image's `/ColorSpace /CS…`, a
  // shading's base space) is already in `resources->color_space`.
  if (dictionary.has_value("ColorSpace")) {
    const Dictionary color_space_table = table(dictionary["ColorSpace"]);
    ColorSpaceContext context;
    bind_parser_io(context, parser);
    // A base/alternate space may be named (referencing another `/ColorSpace`
    // entry); resolve it lazily from the same table, caching the result.
    context.named =
        [&](const std::string &name,
            const std::uint32_t depth) -> std::shared_ptr<ColorSpaceDef> {
      if (const auto it = resources->color_space.find(name);
          it != resources->color_space.end()) {
        return it->second;
      }
      if (color_space_table.has_value(name)) {
        auto def =
            parse_color_space(color_space_table.get(name), context, depth);
        resources->color_space[name] = def;
        return def;
      }
      return nullptr;
    };
    for (const auto &[key, value] : color_space_table) {
      if (!resources->color_space.contains(key)) {
        resources->color_space[key] = parse_color_space(value, context);
      }
    }
  }

  if (dictionary.has_value("XObject")) {
    const Dictionary x_object_table = table(dictionary["XObject"]);
    for (const auto &[key, value] : x_object_table) {
      if (XObject *x_object = parse_x_object(state, value, resources);
          x_object != nullptr) {
        resources->x_object[key] = x_object;
      }
    }
  }

  if (dictionary.has_value("Shading")) {
    const Dictionary shading_table = table(dictionary["Shading"]);
    for (const auto &[key, value] : shading_table) {
      if (auto shading = parse_shading_resource(state, value, resources)) {
        resources->shading[key] = std::move(shading);
      }
    }
  }

  if (dictionary.has_value("Pattern")) {
    const Dictionary pattern_table = table(dictionary["Pattern"]);
    for (const auto &[key, value] : pattern_table) {
      if (value.is_reference()) {
        resources->pattern[key] =
            parse_pattern(state, value.as_reference(), resources);
      }
    }
  }

  if (dictionary.has_value("ExtGState")) {
    // Named graphics-state parameter dictionaries for `gs`; resolved eagerly
    // (like `/Properties`) so extraction reads `ca`/`CA`/`/BM` without a parser
    // handle.
    const Dictionary ext_g_state_table = table(dictionary["ExtGState"]);
    for (const auto &[key, value] : ext_g_state_table) {
      Object resolved = parser.resolve_object_copy(value);
      // Resolve a `/SMask` transparency group eagerly (its `/G` form XObject),
      // so the extractor renders the mask without a parser handle. `/None` (a
      // name) and other non-dictionaries carry no mask.
      if (resolved.is_dictionary() &&
          resolved.as_dictionary().has_value("SMask")) {
        const Object smask =
            parser.resolve_object_copy(resolved.as_dictionary()["SMask"]);
        if (smask.is_dictionary()) {
          if (auto def = parse_soft_mask(state, smask.as_dictionary())) {
            resources->ext_g_state_soft_mask[key] = std::move(def);
          }
        }
      }
      resources->ext_g_state[key] = std::move(resolved);
    }
  }

  if (dictionary.has_key("Properties") && !dictionary["Properties"].is_null()) {
    // Named property lists for `BDC`; resolved eagerly so text extraction can
    // recover `/ActualText` without a parser handle (cf. form XObjects).
    const Dictionary property_table = table(dictionary["Properties"]);
    for (const auto &[key, value] : property_table) {
      resources->properties[key] = parser.resolve_object_copy(value);
    }
  }

  return resources;
}

/// 12.5.5: fit the appearance's `/Matrix`-transformed `/BBox` onto `/Rect`. A
/// degenerate box or rect yields the identity.
util::math::Transform2D
fit_appearance_to_rect(const std::array<double, 4> &bbox,
                       const util::math::Transform2D &matrix,
                       const std::vector<double> &rect) {
  if (rect.size() < 4) {
    return {};
  }
  const std::array<std::array<double, 2>, 4> corners{
      matrix.apply(bbox[0], bbox[1]), matrix.apply(bbox[2], bbox[1]),
      matrix.apply(bbox[2], bbox[3]), matrix.apply(bbox[0], bbox[3])};
  double x_min = corners[0][0];
  double x_max = corners[0][0];
  double y_min = corners[0][1];
  double y_max = corners[0][1];
  for (const std::array<double, 2> &corner : corners) {
    x_min = std::min(x_min, corner[0]);
    x_max = std::max(x_max, corner[0]);
    y_min = std::min(y_min, corner[1]);
    y_max = std::max(y_max, corner[1]);
  }

  const double rect_x0 = std::min(rect[0], rect[2]);
  const double rect_y0 = std::min(rect[1], rect[3]);
  const double rect_width = std::abs(rect[2] - rect[0]);
  const double rect_height = std::abs(rect[3] - rect[1]);
  const double box_width = x_max - x_min;
  const double box_height = y_max - y_min;
  const double sx = box_width > 0 ? rect_width / box_width : 1;
  const double sy = box_height > 0 ? rect_height / box_height : 1;

  return {sx, 0, 0, sy, rect_x0 - sx * x_min, rect_y0 - sy * y_min};
}

/// 12.5.5: `/AP /N` is either the form itself or a dictionary of states that
/// `/AS` selects (a check box's `/Off` and `/Yes`).
void parse_annotation_appearance(State &state, const Dictionary &dictionary,
                                 Annotation &annotation) {
  DocumentParser &parser = state.parser();

  // A popup paints only while its parent is open, a viewer state we do not
  // have (12.5.6.14).
  if (parser.resolve_object_copy(dictionary.get("Subtype")).as_name_opt() ==
      "Popup") {
    return;
  }
  // `/F` (12.5.3): Hidden (bit 2) and NoView (bit 6) keep it off the page.
  if (dictionary.has_key("F")) {
    const Object flags = parser.resolve_object_copy(dictionary["F"]);
    if (flags.is_integer() && (flags.as_integer() & 0x22) != 0) {
      return;
    }
  }
  if (!dictionary.has_key("AP")) {
    return;
  }
  const Object appearances = parser.resolve_object_copy(dictionary["AP"]);
  if (!appearances.is_dictionary() ||
      !appearances.as_dictionary().has_key("N")) {
    return;
  }

  Object normal = appearances.as_dictionary()["N"];
  const Object resolved = parser.resolve_object_copy(normal);
  if (!resolved.is_dictionary()) {
    return;
  }
  // A stream carries `/BBox`; anything else is the state sub-dictionary.
  if (!resolved.as_dictionary().has_key("BBox")) {
    const Object as = parser.resolve_object_copy(dictionary.get("AS"));
    if (!as.is_name() || !resolved.as_dictionary().has_key(as.as_name())) {
      return; // no state in force names an appearance
    }
    normal = resolved.as_dictionary()[as.as_name()];
  }

  XObject *appearance = parse_x_object(state, normal, nullptr);
  if (appearance == nullptr || appearance->subtype != XObject::Subtype::form ||
      !appearance->bbox.has_value()) {
    return;
  }
  // Without a `/Rect` there is nowhere to put it (12.5.2 requires one).
  // `/Rect` corners are commonly indirect, and one resolve reaches only the
  // array.
  Object rect = parser.resolve_object_copy(dictionary.get("Rect"));
  parser.deep_resolve_object(rect);
  if (!rect.is_array()) {
    return;
  }
  std::vector<double> corners;
  for (const Object &corner : rect.as_array()) {
    const std::optional<Real> value = corner.as_real_opt();
    if (!value.has_value()) {
      return;
    }
    corners.push_back(*value);
  }

  annotation.appearance = appearance;
  annotation.appearance_transform =
      fit_appearance_to_rect(*appearance->bbox, appearance->matrix, corners);
  if (const std::optional<Real> alpha =
          parser.resolve_object_copy(dictionary.get("CA")).as_real_opt();
      alpha.has_value()) {
    annotation.appearance_alpha = std::clamp(*alpha, 0.0, 1.0);
  }
}

Annotation *parse_annotation(State &state, const Dictionary &dictionary) {
  auto *annotation = state.document().create_element<Annotation>();
  annotation->object = Object(dictionary);
  parse_annotation_appearance(state, dictionary, *annotation);
  return annotation;
}

Annotation *parse_annotation(State &state, const ObjectReference &reference) {
  IndirectObject object = state.parser().read_object(reference);
  if (!object.object.is_dictionary()) {
    ODR_WARNING(state.parser().logger(),
                "pdf: annotation " << reference << " is not a dictionary");
    return nullptr;
  }
  Annotation *annotation =
      parse_annotation(state, object.object.as_dictionary());
  annotation->object_reference = reference;
  read_part(state.parser(), "the mark of annotation " + reference.to_string(),
            [&] {
              annotation->mark =
                  state.mark_reader().read(annotation->object.as_dictionary());
            });
  return annotation;
}

/// `reference` is null for a page written directly into `/Kids`.
Page *parse_page(State &state, const ObjectReference &reference,
                 const Dictionary &dictionary, Pages *parent,
                 PageAttributes attributes) {
  DocumentParser &parser = state.parser();
  Document &document = state.document();

  Page *page = document.create_element<Page>();

  page->object_reference = reference;
  page->object = Object(dictionary);
  page->parent = parent;

  // the page overlays its own inheritable entries, then the accumulated
  // attributes are resolved into the page with Table-30 defaults (7.7.3.4)
  attributes.overlay(dictionary);
  const Object resources = attributes.resolve_into(*page, parser, reference);
  page->resources = parse_resources(state, resources);

  // `/Contents` is optional, and is one stream or an array of them (7.7.3.3).
  // Resolve first, so a reference *to an array* expands rather than being
  // mistaken for a single stream.
  // An entry that is no stream (null, freed by an incremental update) is
  // skipped, as qpdf does.
  const auto add_contents = [&](const Object &entry) {
    if (entry.is_reference() &&
        parser.read_object(entry.as_reference()).has_stream) {
      page->contents_reference.push_back(entry.as_reference());
      return;
    }
    ODR_WARNING(parser.logger(), "pdf: page " << reference
                                              << " skips a /Contents entry "
                                                 "that is not a stream");
  };
  if (dictionary.has_key("Contents")) {
    const std::string what = "/Contents of page " + reference.to_string();
    read_part_or_rebuild(parser, what, [&] {
      const Object &contents = dictionary["Contents"];
      const Object resolved_contents = parser.resolve_object_copy(contents);
      if (resolved_contents.is_array()) {
        for (const Object &e : resolved_contents.as_array()) {
          read_part_or_rebuild(parser, "a part of " + what,
                               [&] { add_contents(e); });
        }
      } else {
        add_contents(contents);
      }
    });
  }

  Object annotations;
  const Object &list = dictionary.get("Annots");
  if (!read_part(parser, "/Annots of page " + reference.to_string(),
                 [&] { annotations = parser.resolve_object_copy(list); })) {
    // only a reference is read, so nothing else fails
    state.add_unread_annotation(list.as_reference());
  }
  if (!annotations.is_null() && !annotations.is_array()) {
    ODR_WARNING(parser.logger(), "pdf: page "
                                     << reference
                                     << " has an /Annots that is no array");
  } else if (annotations.is_array()) {
    for (const Object &annotation : annotations.as_array()) {
      // entries are usually indirect references, but inline annotation
      // dictionaries are equally valid (12.5.2)
      const auto read = [&] {
        if (annotation.is_reference()) {
          if (Annotation *parsed =
                  parse_annotation(state, annotation.as_reference());
              parsed != nullptr) {
            page->annotations.push_back(parsed);
          }
        } else if (annotation.is_dictionary()) {
          page->annotations.push_back(
              parse_annotation(state, annotation.as_dictionary()));
        }
      };
      // one that reads but makes no sense is no reason to scan the file
      if (!read_part(parser, "an annotation of page " + reference.to_string(),
                     read) &&
          annotation.is_reference() &&
          !reads(parser, annotation.as_reference())) {
        state.add_unread_annotation(annotation.as_reference());
      }
    }
  }

  return page;
}

/// Null for a node the tree has named already, or one too deep.
Pages *parse_pages(State &state, const ObjectReference &reference,
                   PageAttributes attributes) {
  DocumentParser &parser = state.parser();
  const PagesScope scope(state, reference);
  if (!scope.entered()) {
    ODR_WARNING(parser.logger(), "pdf: skipping page tree node "
                                     << reference
                                     << ", named twice or too deep");
    return nullptr;
  }

  Document &document = state.document();

  auto *pages = document.create_element<Pages>();

  IndirectObject object = parser.read_object(reference);
  const Dictionary &dictionary = object.object.as_dictionary();

  pages->object_reference = reference;
  pages->object = Object(dictionary);

  // a catalog whose `/Pages` is the one page itself (qpdf repairs the same)
  if (!dictionary.has_key("Kids")) {
    ODR_WARNING(parser.logger(),
                "pdf: page tree node " << reference << " is a page");
    pages->kids.push_back(
        parse_page(state, reference, dictionary, pages, attributes));
    return pages;
  }

  // this node overlays its own inheritable attributes before recursing
  attributes.overlay(dictionary);

  const Object kids = parser.resolve_object_copy(dictionary["Kids"]);
  for (const Object &kid : kids.as_array()) {
    try {
      if (Element *child = parse_page_or_pages(state, kid, pages, attributes);
          child != nullptr) {
        pages->kids.push_back(child);
      }
    } catch (const std::bad_alloc &) {
      throw;
    } catch (const UnauthenticatedReadError &) {
      throw;
    } catch (const std::exception &e) {
      // once the file has been rebuilt, a page that still does not read (a
      // damaged object, a loop in the tree) is left out, not the document
      if (!parser.is_recovered()) {
        throw;
      }
      ODR_WARNING(parser.logger(),
                  "pdf: skipping a page of " << reference << ": " << e.what());
    }
  }

  return pages;
}

Element *parse_page_or_pages(State &state, const Object &kid, Pages *parent,
                             const PageAttributes &inherited) {
  DocumentParser &parser = state.parser();

  if (kid.is_dictionary()) {
    ODR_WARNING(parser.logger(), "pdf: a page is written into /Kids");
    return parse_page(state, ObjectReference(), kid.as_dictionary(), parent,
                      inherited);
  }

  const ObjectReference &reference = kid.as_reference();
  // TODO we are parsing twice
  IndirectObject object = parser.read_object(reference);
  const Dictionary &dictionary = object.object.as_dictionary();
  std::string type;
  if (const Object &value = dictionary.get("Type"); value.is_name()) {
    type = value.as_name();
  }
  // without a known `/Type`, `/Kids` tells a node from a page, as pdf.js reads
  // it
  if (type != "Pages" && type != "Page") {
    ODR_WARNING(parser.logger(), "pdf: page tree node "
                                     << reference
                                     << " has no /Type of /Pages or /Page");
    type = dictionary.has_key("Kids") ? "Pages" : "Page";
  }

  if (type == "Pages") {
    return parse_pages(state, reference, inherited);
  }
  return parse_page(state, reference, dictionary, parent, inherited);
}

Catalog *parse_catalog(State &state, const ObjectReference &reference) {
  DocumentParser &parser = state.parser();
  Document &document = state.document();

  auto *catalog = document.create_element<Catalog>();

  IndirectObject object = parser.read_object(reference);
  const Dictionary &dictionary = object.object.as_dictionary();
  const ObjectReference &pages_reference = dictionary["Pages"].as_reference();

  catalog->object_reference = reference;
  catalog->object = Object(dictionary);
  catalog->pages = parse_pages(state, pages_reference, {});

  return catalog;
}

bool root_is_a_catalog(DocumentParser &parser, const Dictionary &trailer) {
  const Object root = trailer.get("Root");
  if (!root.is_reference()) {
    return false;
  }
  try {
    const Object &catalog = parser.read_object(root.as_reference()).object;
    return catalog.is_dictionary() && catalog.as_dictionary().has_key("Pages");
  } catch (const std::exception &) {
    return false;
  }
}

/// Whether @p after has more annotations than @p before, and each of its pages,
/// in the same order and with no fewer contents and annotations.
bool gains_annotations(const Document &before, const Document &after) {
  const std::vector<Page *> pages = after.collect_pages();
  auto it = pages.begin();
  bool gains = false;
  for (const Page *page : before.collect_pages()) {
    it = std::find_if(it, pages.end(), [&](const Page *other) {
      return other->object_reference == page->object_reference &&
             other->contents_reference.size() >=
                 page->contents_reference.size() &&
             other->annotations.size() >= page->annotations.size();
    });
    if (it == pages.end()) {
      return false;
    }
    gains |= (*it)->annotations.size() > page->annotations.size();
    ++it;
  }
  return gains;
}

struct ParsedDocument {
  std::unique_ptr<Document> document;
  /// See `State::unread_annotations`.
  std::vector<ObjectReference> unread_annotations;
};

ParsedDocument parse_document_impl(DocumentParser &parser,
                                   const Dictionary &trailer) {
  auto document = std::make_unique<Document>();

  State state(parser, *document);

  document->catalog = parse_catalog(state, trailer["Root"].as_reference());

  return {std::move(document), state.unread_annotations()};
}

} // namespace

DocumentParser::DocumentParser(std::unique_ptr<std::istream> in,
                               std::optional<Decryptor> decryptor,
                               const Logger &logger)
    : m_stream(std::move(in)), m_parser(*m_stream, logger), m_logger{logger} {
  try {
    auto [xref, trailer] = read_trailer_chain();
    m_xref = std::move(xref);
    m_trailer = std::move(trailer);
  } catch (const std::exception &e) {
    ODR_WARNING(m_logger, "pdf: cross-reference parsing failed ("
                              << e.what() << "), scanning the file to recover");
    recover_xref();
  }

  if (m_trailer.has_key("Encrypt")) {
    // Build an `Authenticator` from the trailer `/Encrypt` and `/ID`
    // (ISO 32000-1 7.6).

    // The `/Encrypt` dictionary's own strings are never encrypted (7.6.2), and
    // need no self-skip guard: resolving it here, before any decryptor exists,
    // caches the raw strings that every later lookup then serves.
    Object encrypt = m_trailer["Encrypt"];
    resolve_object(encrypt);
    if (!encrypt.is_dictionary()) {
      throw std::runtime_error("pdf: /Encrypt is not a dictionary");
    }
    // `/CF` and the crypt filters in it may be indirect.
    if (Dictionary &dictionary = encrypt.as_dictionary();
        dictionary.has_key("CF")) {
      resolve_object(dictionary["CF"]);
      if (dictionary["CF"].is_dictionary()) {
        for (Object &filter :
             dictionary["CF"].as_dictionary() | std::views::values) {
          resolve_object(filter);
        }
      }
    }

    // The trailer /ID[0] feeds the R 2-4 key derivation (raw bytes).
    std::string id0;
    if (m_trailer.get("ID").is_array()) {
      const Array &id = m_trailer["ID"].as_array();
      if (id.size() > 0 && id[0].is_string()) {
        id0 = id[0].as_string();
      }
    }

    // Set only now: `read_object` throws on an encrypted-but-unauthenticated
    // read, and the resolution above runs before any decryptor exists. This
    // records that the file *declares* encryption, so an unsupported handler
    // still reports as encrypted.
    m_is_encrypted = true;
    m_authenticator = Authenticator::create(encrypt.as_dictionary(), id0);
  }

  // Install the decryptor only after read_trailer_chain(): cross-reference
  // streams are read during that walk and must stay un-decrypted (7.5.8.2).
  m_decryptor = std::move(decryptor);
}

std::istream &DocumentParser::in() { return m_parser.in(); }

FileParser &DocumentParser::parser() { return m_parser; }

const Logger &DocumentParser::logger() const { return m_logger; }

const Xref &DocumentParser::xref() const { return m_xref; }

const Dictionary &DocumentParser::trailer() const { return m_trailer; }

std::optional<std::uint32_t> DocumentParser::start_xref_position() const {
  return m_start_xref_position;
}

std::optional<DocumentParser::XrefKind> DocumentParser::xref_kind() const {
  return m_xref_kind;
}

bool DocumentParser::is_recovered() const { return m_recovered; }

std::uint64_t DocumentParser::highest_object_id() const {
  // keyed by `ObjectReference`, which orders by id first
  return m_xref.table.empty() ? 0 : m_xref.table.rbegin()->first.id;
}

bool DocumentParser::is_encrypted() const { return m_is_encrypted; }

bool DocumentParser::is_authenticated() const {
  return m_is_encrypted && m_decryptor.has_value();
}

const std::optional<Authenticator> &DocumentParser::authenticator() const {
  return m_authenticator;
}

const std::optional<Decryptor> &DocumentParser::decryptor() const {
  return m_decryptor;
}

bool DocumentParser::authenticate(const std::string &password) {
  if (m_decryptor.has_value()) {
    throw std::runtime_error("pdf: document is already authenticated");
  }
  if (!m_authenticator.has_value()) {
    throw std::runtime_error("pdf: document is not encrypted");
  }
  m_decryptor = m_authenticator->authenticate(password);
  return m_decryptor.has_value();
}

const IndirectObject &
DocumentParser::read_object(const ObjectReference &reference) {
  if (const auto it = m_objects.find(reference); it != std::end(m_objects)) {
    return it->second;
  }

  IndirectObject object;
  object.reference = reference;

  const auto entry_it = m_xref.table.find(reference);
  if (entry_it == std::end(m_xref.table)) {
    // a generation above the one object of its number cannot be a stale
    // reference to a reused number, so it is a writer's mistake and names that
    // object, as MuPDF reads it; a lower one stays a reference to a deleted
    // object
    if (const auto same_id =
            m_xref.table.lower_bound(ObjectReference(reference.id, 0));
        same_id != std::end(m_xref.table) &&
        same_id->first.id == reference.id &&
        same_id->first.generation < reference.generation &&
        !same_id->second.is_free() &&
        (std::next(same_id) == std::end(m_xref.table) ||
         std::next(same_id)->first.id != reference.id)) {
      ODR_WARNING(m_logger,
                  "pdf: object " << reference << " is " << same_id->first);
      return read_object(same_id->first);
    }
    ODR_WARNING(m_logger, "pdf: object " << reference
                                         << " not in cross-reference table, "
                                            "treating as null");
  } else if (const Xref::Entry &entry = entry_it->second; entry.is_used()) {
    in().clear();
    in().seekg(entry.as_used().position);
    object = parser().read_indirect_object();
    if (object.reference != reference) {
      throw std::runtime_error(
          "PDF object reference does not match its xref entry");
    }
    // Decrypt string leaves (7.6.2). The /Encrypt dictionary needs no special
    // case here: it is read and cached during construction before the
    // decryptor is installed, so its un-decrypted /O,/U,… strings are served
    // from the cache and never reach this path.
    if (is_encrypted() && !is_authenticated()) {
      throw UnauthenticatedReadError();
    }
    if (m_decryptor.has_value()) {
      m_decryptor->decrypt_strings(object.object, object.reference);
    }
  } else if (entry.is_compressed()) {
    const auto &[stream_id, index] = entry.as_compressed();
    const ObjectStream &members =
        load_object_stream(ObjectReference(stream_id, 0));
    if (index >= members.size()) {
      throw std::runtime_error("object stream member index out of range");
    }
    if (members[index].id != reference.id) {
      throw std::runtime_error(
          "PDF object stream member does not match its xref entry");
    }
    object.object = members[index].object;
  } else {
    ODR_WARNING(m_logger, "pdf: reference " << reference
                                            << " to freed object, treating "
                                               "as null");
  }

  return m_objects.emplace(reference, std::move(object)).first->second;
}

const ObjectStream &
DocumentParser::load_object_stream(const ObjectReference &reference) {
  if (const auto it = m_object_streams.find(reference);
      it != std::end(m_object_streams)) {
    return it->second;
  }

  const ObjectStreamScope scope(*this, reference);
  if (!scope.entered()) {
    throw std::runtime_error("cyclic object stream reference " +
                             reference.to_string());
  }

  const IndirectObject &object = read_object(reference);
  if (!object.has_stream) {
    throw std::runtime_error("object stream " + reference.to_string() +
                             " has no stream data");
  }
  const Dictionary &dictionary = object.object.as_dictionary();

  const std::string data = read_decoded_stream(object);
  const std::uint32_t n =
      checked_file_index(resolve_object_copy(dictionary["N"]).as_integer());
  const std::uint32_t first =
      checked_file_index(resolve_object_copy(dictionary["First"]).as_integer());

  util::stream::ViewStream in(data);
  return m_object_streams
      .emplace(reference, FileParser(in).read_object_stream(n, first))
      .first->second;
}

bool DocumentParser::enter_object_stream(const ObjectReference &reference) {
  return m_active_object_streams.insert(reference).second;
}

void DocumentParser::leave_object_stream(const ObjectReference &reference) {
  m_active_object_streams.erase(reference);
}

DocumentParser::ObjectStreamScope::ObjectStreamScope(
    DocumentParser &parser, const ObjectReference &reference)
    : m_parser{&parser}, m_reference{reference},
      m_entered{parser.enter_object_stream(reference)} {}

DocumentParser::ObjectStreamScope::~ObjectStreamScope() {
  if (m_entered) {
    m_parser->leave_object_stream(m_reference);
  }
}

std::string
DocumentParser::read_object_stream(const ObjectReference &reference) {
  return read_object_stream(read_object(reference));
}

std::string DocumentParser::read_object_stream(const IndirectObject &object) {
  Object length = object.object.as_dictionary().get("Length");
  try {
    resolve_object(length);
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(logger(), "pdf: stream /Length does not read: " << e.what());
    length = Object();
  }

  in().clear();
  // a stream object always carries a stream position
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
  in().seekg(object.stream_position.value());
  // A missing or unresolvable `/Length` is not fatal: the no-argument overload
  // recovers the extent by scanning to the `endstream`/`endobj` terminator.
  std::string raw =
      length.is_integer() && length.as_integer() >= 0
          ? m_parser.read_stream(checked_file_index(length.as_integer()))
          : m_parser.read_stream();

  // Decrypt before filter decoding (7.6.2). Cross-reference streams are read
  // during the trailer-chain walk, before the decryptor exists, so they are
  // never decrypted (7.5.8.2); object streams are decrypted here as a whole,
  // leaving their members' plaintext.
  if (is_encrypted() && !is_authenticated()) {
    throw UnauthenticatedReadError();
  }
  if (m_decryptor.has_value()) {
    raw = m_decryptor->decrypt_stream(object.reference, raw);
  }
  return raw;
}

std::string
DocumentParser::read_decoded_stream(const ObjectReference &reference) {
  return read_decoded_stream(read_object(reference));
}

std::string DocumentParser::read_decoded_stream(const IndirectObject &object) {
  std::string raw = read_object_stream(object);

  const Dictionary &dictionary = object.object.as_dictionary();
  Object filter;
  Object decode_parms;
  if (dictionary.has_key("Filter")) {
    filter = deep_resolve_object_copy(dictionary["Filter"]);
  }
  if (dictionary.has_key("DecodeParms")) {
    decode_parms = deep_resolve_object_copy(dictionary["DecodeParms"]);
  }

  DecodeResult result =
      decode(filter, decode_parms, std::move(raw), {}, m_logger);
  if (result.stopped_at_filter.has_value()) {
    throw std::runtime_error("unexpected image filter: " +
                             *result.stopped_at_filter);
  }
  return std::move(result.data);
}

void DocumentParser::resolve_object(Object &object) {
  if (object.is_reference()) {
    object = read_object(object.as_reference()).object;
  }
}

void DocumentParser::deep_resolve_object(Object &object) {
  if (object.is_reference()) {
    object = read_object(object.as_reference()).object;
  } else if (object.is_array()) {
    for (Object &e : object.as_array()) {
      deep_resolve_object(e);
    }
  } else if (object.is_dictionary()) {
    for (Object &v : object.as_dictionary() | std::views::values) {
      deep_resolve_object(v);
    }
  }
}

Object DocumentParser::resolve_object_copy(Object object) {
  resolve_object(object);
  return object;
}

Object DocumentParser::deep_resolve_object_copy(Object object) {
  deep_resolve_object(object);
  return object;
}

DocumentParser::XrefSection
DocumentParser::read_xref_section(const std::uint32_t position) {
  in().clear();
  in().seekg(position);
  parser().parser().skip_whitespace();

  if (!parser().parser().peek_number()) {
    // classic cross-reference table
    Xref xref = parser().read_xref();
    parser().parser().skip_whitespace();
    Trailer trailer = parser().read_trailer();
    return {std::move(xref), std::move(trailer.dictionary), XrefKind::table};
  }

  // cross-reference stream (ISO 32000-1 7.5.8); its dictionary doubles as
  // the trailer dictionary
  const IndirectObject object = parser().read_indirect_object();
  const Dictionary &dictionary = object.object.as_dictionary();

  if (!object.has_stream) {
    throw std::runtime_error("cross-reference stream has no stream data");
  }
  if (!dictionary.get("Type").is_name() ||
      dictionary["Type"].as_name() != "XRef") {
    ODR_WARNING(m_logger, "pdf: cross-reference stream at "
                              << position << " is not marked /Type /XRef");
  }

  // `/Filter`, `/DecodeParms` and `/Length` are required to be direct in
  // cross-reference streams (7.5.8.2), so no reference resolution here.
  std::string data = read_object_stream(object);
  const DecodeResult decoded = decode(
      dictionary.get("Filter"), dictionary.get("DecodeParms"), std::move(data));
  if (decoded.stopped_at_filter.has_value()) {
    throw std::runtime_error("unexpected image filter in cross-reference "
                             "stream: " +
                             *decoded.stopped_at_filter);
  }

  const Array &widths = dictionary["W"].as_array();
  if (widths.size() != 3) {
    throw std::runtime_error(
        "expected three field widths in cross-reference stream /W");
  }
  const std::array<std::uint32_t, 3> field_widths = {
      checked_file_index(widths[0].as_integer(), 8),
      checked_file_index(widths[1].as_integer(), 8),
      checked_file_index(widths[2].as_integer(), 8)};

  const auto size = checked_file_index(dictionary["Size"].as_integer());
  std::vector<std::pair<std::uint32_t, std::uint32_t>> subsections;
  if (dictionary.has_key("Index")) {
    const Array &index = dictionary["Index"].as_array();
    if (index.size() % 2 != 0) {
      throw std::runtime_error(
          "PDF cross-reference /Index needs complete pairs");
    }
    for (std::size_t i = 0; i + 1 < index.size(); i += 2) {
      subsections.emplace_back(checked_file_index(index[i].as_integer()),
                               checked_file_index(index[i + 1].as_integer()));
    }
  } else {
    subsections.emplace_back(0, size);
  }

  util::stream::ViewStream in(decoded.data);
  Xref xref = FileParser(in).read_xref_stream_table(field_widths, subsections);
  return {std::move(xref), dictionary, XrefKind::stream};
}

std::pair<Xref, Dictionary> DocumentParser::read_trailer_chain() {
  parser().seek_start_xref();
  const StartXref start_xref = parser().read_start_xref();

  Xref result_xref;
  std::optional<Dictionary> result_trailer;
  std::optional<std::uint32_t> position = start_xref.start;
  std::set<std::uint32_t> visited; // guards against `Prev` cycles

  while (position.has_value() && visited.insert(*position).second) {
    auto [xref, trailer_dict, kind] = read_xref_section(*position);

    // the newest section is the one an appended section chains onto
    if (!m_start_xref_position.has_value()) {
      m_start_xref_position = position;
      m_xref_kind = kind;
    }

    // hybrid-reference file (7.5.8.4): the `XRefStm` entries fill in what
    // the classic table leaves absent or marks free, before older sections
    // are appended
    if (trailer_dict.has_key("XRefStm")) {
      const XrefSection stream_section = read_xref_section(
          checked_file_index(trailer_dict["XRefStm"].as_integer()));
      xref.merge_hybrid(stream_section.xref);
    }

    result_xref.append(xref);

    if (trailer_dict.has_key("Prev")) {
      position = checked_file_index(trailer_dict["Prev"].as_integer());
    } else {
      position.reset();
    }

    if (!result_trailer.has_value()) {
      result_trailer = std::move(trailer_dict);
    }
  }

  // a valid xref chain always sets the trailer
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
  return {std::move(result_xref), std::move(result_trailer).value()};
}

void DocumentParser::recover_xref() {
  // Offsets from the failed attempt may be wrong, so anything cached from it is
  // suspect.
  m_objects.clear();
  m_object_streams.clear();
  m_recovered = true;
  // a partially walked chain may have recorded these before it threw
  m_start_xref_position.reset();
  m_xref_kind.reset();

  std::tie(m_xref, m_trailer) = parser().recover_xref();

  index_object_streams();

  // a /Root that names no object, such as one with the wrong generation, is
  // searched for as a missing one is
  if (!root_is_a_catalog(*this, m_trailer)) {
    recover_root();
  }
  // the catalog search above may run before a decryptor exists; what it read
  // must be read again, decrypted
  m_objects.clear();
  m_object_streams.clear();
}

void DocumentParser::index_object_streams() {
  // Snapshot the directly recovered objects, latest in the file first: reading
  // object streams adds compressed entries, which would invalidate an
  // in-flight iterator.
  std::vector<std::pair<std::uint32_t, ObjectReference>> candidates;
  for (const auto &[reference, entry] : m_xref.table) {
    if (entry.is_used()) {
      candidates.emplace_back(entry.as_used().position, reference);
    }
  }
  std::ranges::sort(candidates, [](const auto &left, const auto &right) {
    return left.first > right.first;
  });

  for (const auto &[position, reference] : candidates) {
    try {
      const IndirectObject &object = read_object(reference);
      if (!object.has_stream || !object.object.is_dictionary()) {
        continue;
      }
      const Dictionary &dictionary = object.object.as_dictionary();
      if (!dictionary.get("Type").is_name() ||
          dictionary["Type"].as_name() != "ObjStm") {
        continue;
      }
      const ObjectStream &members = load_object_stream(reference);
      for (std::size_t i = 0; i < members.size(); ++i) {
        // a direct definition, or a later object stream, already wins
        const auto existing =
            m_xref.table.lower_bound(ObjectReference(members[i].id, 0));
        if (existing != m_xref.table.end() &&
            existing->first.id == members[i].id) {
          continue;
        }
        m_xref.table.try_emplace(
            ObjectReference(members[i].id, 0),
            Xref::Entry(Xref::CompressedEntry{checked_file_index(reference.id),
                                              checked_file_index(i)}));
      }
    } catch (const std::exception &) { // NOLINT(bugprone-empty-catch)
      // an unreadable (or, when encrypted, undecryptable) object stream is
      // simply not indexed
    }
  }
}

void DocumentParser::recover_root() {
  for (const auto &[reference, entry] : m_xref.table) {
    if (entry.is_free()) {
      continue;
    }
    try {
      const IndirectObject &object = read_object(reference);
      if (!object.object.is_dictionary()) {
        continue;
      }
      const Dictionary &dictionary = object.object.as_dictionary();
      if (dictionary.get("Type").is_name() &&
          dictionary["Type"].as_name() == "Catalog") {
        ODR_WARNING(m_logger, "pdf: recovered document catalog " << reference);
        m_trailer["Root"] = Object(reference);
        return;
      }
    } catch (const std::exception &) { // NOLINT(bugprone-empty-catch)
      // skip objects that fail to read during the catalog search
    }
  }
  ODR_WARNING(m_logger, "pdf: recovery found no document catalog");
}

std::unique_ptr<Document> DocumentParser::parse_document() {
  ParsedDocument parsed;
  try {
    parsed = parse_document_impl(*this, m_trailer);
  } catch (const std::exception &e) {
    // The cross-reference table parsed cleanly but does not describe a usable
    // document (no `/Root`, offsets pointing at the wrong objects, …). Scan the
    // file once and retry; if recovery already ran, give up.
    if (m_recovered) {
      throw;
    }
    ODR_WARNING(m_logger, "pdf: building the document failed ("
                              << e.what() << "), scanning the file to recover");
    recover_xref();
    return parse_document_impl(*this, m_trailer).document;
  }

  if (!m_recovered && !parsed.unread_annotations.empty()) {
    if (std::unique_ptr<Document> rebuilt =
            parse_rebuilt(*parsed.document, parsed.unread_annotations);
        rebuilt != nullptr) {
      return rebuilt;
    }
  }
  return std::move(parsed.document);
}

std::unique_ptr<Document>
DocumentParser::parse_rebuilt(const Document &document,
                              const std::span<const ObjectReference> unread) {
  Xref xref = std::move(m_xref);
  Dictionary trailer = std::move(m_trailer);
  const std::optional<std::uint32_t> start_xref_position =
      m_start_xref_position;
  const std::optional<XrefKind> xref_kind = m_xref_kind;
  std::map<ObjectReference, IndirectObject> objects = std::move(m_objects);
  std::map<ObjectReference, ObjectStream> object_streams =
      std::move(m_object_streams);

  ODR_WARNING(m_logger, "pdf: scanning the file for annotations");
  try {
    recover_xref();
    if (std::ranges::any_of(unread, [&](const ObjectReference &reference) {
          return reads(*this, reference);
        })) {
      std::unique_ptr<Document> rebuilt =
          parse_document_impl(*this, m_trailer).document;
      if (gains_annotations(document, *rebuilt)) {
        return rebuilt;
      }
    }
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(m_logger, "pdf: the scan found no document: " << e.what());
  }

  m_xref = std::move(xref);
  m_trailer = std::move(trailer);
  m_recovered = false;
  m_start_xref_position = start_xref_position;
  m_xref_kind = xref_kind;
  m_objects = std::move(objects);
  m_object_streams = std::move(object_streams);
  return nullptr;
}

} // namespace odr::internal::pdf

std::optional<odr::PdfRect>
odr::internal::pdf::read_rect(DocumentParser &parser, const Object &object) {
  Object rect = parser.resolve_object_copy(object);
  if (!rect.is_array() || rect.as_array().size() != 4) {
    return std::nullopt;
  }
  std::array<double, 4> corners{};
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const std::optional<Real> value =
        parser.resolve_object_copy(rect.as_array()[i]).as_real_opt();
    if (!value.has_value()) {
      return std::nullopt;
    }
    corners[i] = *value;
  }
  return PdfRect{
      std::min(corners[0], corners[2]), std::min(corners[1], corners[3]),
      std::max(corners[0], corners[2]), std::max(corners[1], corners[3])};
}

std::string odr::internal::pdf::read_page_content(DocumentParser &parser,
                                                  const Page &page) {
  std::string content;
  for (const ObjectReference &reference : page.contents_reference) {
    content += read_content_stream(parser, reference);
    content += '\n';
  }
  return content;
}
