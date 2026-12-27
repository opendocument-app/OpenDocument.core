#include <odr/internal/pdf/pdf_page_extractor.hpp>

#include <odr/logger.hpp>

#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_filter.hpp>
#include <odr/internal/pdf/pdf_graphics_operator.hpp>
#include <odr/internal/pdf/pdf_graphics_operator_parser.hpp>
#include <odr/internal/pdf/pdf_graphics_state.hpp>
#include <odr/internal/pdf/pdf_image.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace odr::internal::pdf {
namespace {

Font *lookup_font(const Resources &resources, const std::string &name,
                  const Logger &logger, std::set<std::string> &warned) {
  if (const auto it = resources.font.find(name); it != resources.font.end()) {
    return it->second;
  }
  if (warned.insert(name).second) {
    ODR_WARNING(logger, "pdf: unknown font resource '" + name +
                            "', emitting raw codes");
  }
  return nullptr;
}

/// `/ActualText` of a `BDC` property-list dictionary, decoded to UTF-8, or
/// `nullopt` when the dictionary carries none.
std::optional<std::string> actual_text(const Dictionary &properties) {
  if (properties.has_key("ActualText") &&
      properties["ActualText"].is_string()) {
    return decode_text_string(properties["ActualText"].as_string());
  }
  return std::nullopt;
}

/// One open marked-content sequence (`BMC`/`BDC` … `EMC`). Only `/ActualText`
/// is modelled: when present it overrides the per-glyph Unicode of the whole
/// sequence (ISO 32000-1 14.9.4), emitted once (`consumed`) then suppressed.
struct MarkedContent {
  std::optional<std::string> actual_text;
  bool consumed{false};
};
using MarkedContentStack = std::vector<MarkedContent>;

/// The extraction text of a shown segment. The nearest enclosing
/// `/ActualText` wins, emitted once and then suppressed; otherwise the font's
/// code -> Unicode chain, whose empty result is reported as `no_unicode`.
struct ResolvedText {
  std::string text;
  bool no_unicode{false};
};

/// Adobe's corporate-use small capitals and old-style figures (`Asmall` is
/// U+F761, `zerooldstyle` U+F730) mirror ASCII and Latin-1 at U+F700. Their
/// letters are what a search or a copy wants; the glyphs drawn stay the same.
std::string fold_adobe_small_caps(const std::string &text) {
  std::string result;
  for (std::string_view rest = text; !rest.empty();) {
    const char32_t c = util::string::next_utf8(rest);
    util::string::append_c32(c >= 0xf721 && c <= 0xf7ff ? c - 0xf700 : c,
                             result);
  }
  return result;
}

ResolvedText resolve_text(MarkedContentStack &marked, const Font *font,
                          const std::string &codes) {
  for (MarkedContent &entry : marked | std::views::reverse) {
    if (entry.actual_text.has_value()) {
      if (entry.consumed) {
        return {};
      }
      entry.consumed = true;
      return {*entry.actual_text, false};
    }
  }
  if (font == nullptr) {
    return {codes, false}; // unknown font: historic raw-code passthrough
  }
  std::string unicode = fold_adobe_small_caps(font->to_unicode(codes));
  const bool no_unicode = unicode.empty() && !codes.empty();
  return {std::move(unicode), no_unicode};
}

/// Per-code advances of a shown string and their total, in text-space units.
struct SegmentAdvances {
  /// Advance of each character code, in code order. Sums to `total`.
  std::vector<double> advances;
  /// Total advance applied to the text matrix after the segment.
  double total{0};
};

/// Advance of each code in a shown string and their total, in text-space units:
/// the per-code glyph width times the font size, plus char spacing (every code)
/// and word spacing (single-byte code 0x20 only), each scaled by horizontal
/// scaling (ISO 32000-1 9.4.4).
SegmentAdvances segment_advances(const GraphicsState::Text &text,
                                 const Font &font, const std::string &codes) {
  const double scaling = text.horizontal_scaling / 100.0;
  SegmentAdvances result;
  for (const std::uint32_t code : font.codes(codes)) {
    double tx = font.advance_width(code) * text.size + text.char_spacing;
    if (!font.composite && code == ' ') {
      tx += text.word_spacing;
    }
    tx *= scaling;
    result.advances.push_back(tx);
    result.total += tx;
  }
  return result;
}

/// Previous segment’s advanced pen position and writing direction, in user
/// space. Tracks extracted and pending spaces for inter-word gap inference.
struct Pen {
  std::array<double, 2> position{0, 0};
  std::array<double, 2> direction{1, 0};
  double em{0};
  bool trailing_space{false};
  bool pending_space{false};
};

/// Whether a space should be inferred before a segment starting at `start`
/// (user space). A forward gap past ~0.2 em along the writing line (a word
/// break) or a perpendicular jump past ~0.5 em (a new line) triggers one,
/// scaled by the previous segment's em so it tracks the font size.
bool infer_space(const Pen &pen, const std::array<double, 2> &start) {
  if (pen.em <= 0 || pen.trailing_space) {
    return false;
  }
  const double gap_x = start[0] - pen.position[0];
  const double gap_y = start[1] - pen.position[1];
  const double along = gap_x * pen.direction[0] + gap_y * pen.direction[1];
  const double perp = std::hypot(gap_x - along * pen.direction[0],
                                 gap_y - along * pen.direction[1]);
  constexpr double word_gap = 0.2;
  constexpr double new_line = 0.5;
  if (perp > new_line * pen.em) {
    return true; // a different line
  }
  return along > word_gap * pen.em; // a within-line word break
}

/// Emit one placed segment and advance the text matrix by its width.
void show(std::vector<PageElement> &out, GraphicsState &state,
          MarkedContentStack &marked, std::optional<Pen> &pen,
          std::string codes, Font *font,
          const bool render_as_graphics = false) {
  const GraphicsState::Text &text = state.current().text;

  TextElement element;
  element.transform = state.text_placement_transform();
  element.font = font;
  element.render_as_graphics = render_as_graphics;
  element.size = text.size;
  element.char_spacing = text.char_spacing;
  element.word_spacing = text.word_spacing;
  element.horizontal_scaling = text.horizontal_scaling;
  element.rise = text.rise;
  element.rendering_mode = text.rendering_mode;
  element.fill_color = state.current().other_color;
  element.stroke_color = state.current().stroke_color;
  element.fill_alpha = state.current().general.fill_alpha;
  element.stroke_alpha = state.current().general.stroke_alpha;
  element.blend_mode = state.current().general.blend_mode;
  ResolvedText resolved = resolve_text(marked, font, codes);
  element.text = std::move(resolved.text);
  element.no_unicode = resolved.no_unicode;
  element.codes = std::move(codes);
  if (font != nullptr) {
    auto [advances, total] = segment_advances(text, *font, element.codes);
    element.width = total;
    element.advances = std::move(advances);
    if (element.rendering_mode >= TextRenderingMode::fill_clip) {
      state.add_text_clip({font, element.transform, element.size,
                           element.horizontal_scaling, element.codes,
                           element.advances});
    }
  }

  // Space inference: prepend a space when the segment starts far
  // enough past the previous one's pen. The geometry is read from the placement
  // transform (origin and writing-line basis) in user space.
  const util::math::Transform2D &m = element.transform;
  const std::array<double, 2> start{m.e, m.f};
  const double basis = std::hypot(m.a, m.b);
  const std::array<double, 2> direction =
      basis > 0 ? std::array<double, 2>{m.a / basis, m.b / basis}
                : std::array<double, 2>{1, 0};
  // Nothing extractable can carry no break, so hold it on the pen.
  const bool break_here =
      pen.has_value() && (infer_space(*pen, start) || pen->pending_space);
  if (!element.text.empty() && element.text.front() != ' ' && break_here) {
    element.text.insert(element.text.begin(), ' ');
    element.leading_space_inferred = true;
  }
  // A segment with no extractable text (suppressed glyphs, `no_unicode`, or a
  // subsequent show inside an already-emitted `/ActualText` span) must not
  // clear a trailing space carried by the previous segment, or the next gap
  // would infer a second space.
  const bool trailing_space = element.text.empty()
                                  ? (pen.has_value() && pen->trailing_space)
                                  : element.text.back() == ' ';

  const double advance = element.width;
  const bool element_text_empty = element.text.empty();
  out.push_back(std::move(element));
  state.advance_text(advance, 0);

  // Record the pen at the true post-advance origin (so `TJ` adjustments and any
  // explicit repositioning before the next segment fold into the next gap).
  const util::math::Transform2D after = state.text_placement_transform();
  pen = Pen{{after.e, after.f},
            direction,
            text.size * basis,
            trailing_space,
            element_text_empty && break_here};
}

/// Resolve a colour-space operator (`cs`/`CS`): set the active colour space on
/// `color` from the resource `/ColorSpace` table (or a device space named
/// inline) and reset it to the space's initial colour (ISO 32000-1 8.6.8).
void set_color_space(GraphicsState::Color &color, const std::string &name,
                     const Resources &resources) {
  color = GraphicsState::Color{};
  if (name == "DeviceGray" || name == "G") {
    color.space = ColorSpace::device_grey;
  } else if (name == "DeviceRGB" || name == "RGB") {
    color.space = ColorSpace::device_rgb;
  } else if (name == "DeviceCMYK" || name == "CMYK") {
    color.space = ColorSpace::device_cmyk;
    color.cmyk = {0, 0, 0, 1}; // initial DeviceCMYK colour is black
  } else if (const auto it = resources.color_space.find(name);
             it != resources.color_space.end() && it->second != nullptr) {
    color.def = it->second.get();
    color.space = ColorSpace::device_rgb;
    color.rgb = color.def->to_rgb(color.def->initial_components());
  } else {
    color.space = ColorSpace::unknown;
  }
}

/// Apply `sc`/`scn`/`SC`/`SCN` (ISO 32000-1 8.6.8): convert the components
/// through the active colour space, or — with no resource space — read them as
/// a device colour by their count. A trailing name selects a `/Pattern`,
/// resolved at paint time; an uncoloured tiling pattern also carries the
/// components, which still resolve into the fill colour.
void set_color(GraphicsState::Color &color, const GraphicsOperator &op) {
  std::vector<double> components;
  std::string pattern_name;
  for (const Object &argument : op.arguments) {
    if (argument.is_name()) {
      pattern_name = argument.as_name();
    } else if (argument.is_real()) {
      components.push_back(argument.as_real());
    }
  }
  color.pattern = pattern_name;
  if (!pattern_name.empty() && components.empty()) {
    // A coloured pattern (or shading pattern) carries no components; the
    // pattern is resolved at paint time and any underlying colour is left
    // as-is.
    return;
  }
  if (color.def != nullptr) {
    color.space = ColorSpace::device_rgb;
    color.rgb = color.def->to_rgb(components);
    return;
  }
  switch (components.size()) {
  case 1:
    color.space = ColorSpace::device_grey;
    color.grey = components[0];
    break;
  case 3:
    color.space = ColorSpace::device_rgb;
    color.rgb = {components[0], components[1], components[2]};
    break;
  case 4:
    color.space = ColorSpace::device_cmyk;
    color.cmyk = {components[0], components[1], components[2], components[3]};
    break;
  default:
    break;
  }
}

/// Resolve a graphics-state colour to sRGB in [0, 1]. Non-device spaces have
/// already been converted to `rgb` by `set_color`/`set_color_space` (they set
/// `space` to `device_rgb`). Used to paint a stencil image mask in the current
/// fill colour.
std::array<double, 3> color_to_rgb(const GraphicsState::Color &color) {
  switch (color.space) {
  case ColorSpace::device_grey:
    return {color.grey, color.grey, color.grey};
  case ColorSpace::device_rgb:
    return {color.rgb[0], color.rgb[1], color.rgb[2]};
  case ColorSpace::device_cmyk:
    return cmyk_to_rgb(color.cmyk[0], color.cmyk[1], color.cmyk[2],
                       color.cmyk[3]);
  case ColorSpace::unknown:
    break;
  }
  return {0, 0, 0};
}

/// The blend-mode names a reader honours (ISO 32000-1 Table 136: the 12
/// separable and 4 non-separable modes, plus `Normal` and its legacy alias
/// `Compatible`). Used to pick a supported entry out of a `/BM` fallback array.
bool is_supported_blend_mode(const std::string &name) {
  static const std::set<std::string> supported = {
      "Normal",    "Compatible", "Multiply",   "Screen",    "Overlay",
      "Darken",    "Lighten",    "ColorDodge", "ColorBurn", "HardLight",
      "SoftLight", "Difference", "Exclusion",  "Hue",       "Saturation",
      "Color",     "Luminosity"};
  return supported.contains(name);
}

/// Form XObjects currently being rendered, by element identity. The parser
/// represents the file faithfully, so the XObject graph may contain cycles
/// (the spec forbids them — ISO 32000-1 8.10.1 — but real files err); this set
/// breaks them at render time.
using ActiveForms = std::set<const XObject *>;

/// Holds `form` on the render stack for its scope, so an operator that throws
/// inside the form and is skipped does not leave it marked as active.
class ActiveFormScope {
public:
  ActiveFormScope(ActiveForms &active, const XObject *form)
      : m_active{&active}, m_form{form}, m_entered{active.insert(form).second} {
  }
  ~ActiveFormScope() {
    if (m_entered) {
      m_active->erase(m_form);
    }
  }
  ActiveFormScope(const ActiveFormScope &) = delete;
  ActiveFormScope &operator=(const ActiveFormScope &) = delete;

  [[nodiscard]] bool entered() const { return m_entered; }

private:
  ActiveForms *m_active;
  const XObject *m_form;
  bool m_entered;
};

/// Counts one level of Type3 glyph nesting for its scope.
class Type3DepthScope {
public:
  explicit Type3DepthScope(GraphicsState &state) : m_state{&state} {
    ++m_state->type3_depth;
  }
  ~Type3DepthScope() { --m_state->type3_depth; }
  Type3DepthScope(const Type3DepthScope &) = delete;
  Type3DepthScope &operator=(const Type3DepthScope &) = delete;

private:
  GraphicsState *m_state;
};

void run_content(const std::string &content, const Resources &resources,
                 GraphicsState &state, std::vector<PageElement> &out,
                 const Logger &logger, std::set<std::string> &warned,
                 ActiveForms &active, MarkedContentStack &marked,
                 std::optional<Pen> &pen);

/// Render a soft-mask definition (`SoftMaskDef`) into a `SoftMask`: run its
/// `/G` transparency group through the page machinery at the establishment CTM,
/// so the mask carries its content in user space. See the definition below.
std::shared_ptr<const SoftMask>
build_soft_mask(const SoftMaskDef &def, const Resources &resources,
                GraphicsState &state, const Logger &logger,
                std::set<std::string> &warned, ActiveForms &active);

/// Applies ExtGState stroke parameters, opacity, blend mode and soft mask
/// (ISO 32000-1 8.4.5). BM uses the first supported fallback; SMask None
/// clears.
void apply_ext_g_state(const std::string &name, const Resources &resources,
                       GraphicsState &state, const Logger &logger,
                       std::set<std::string> &warned, ActiveForms &active) {
  const auto it = resources.ext_g_state.find(name);
  if (it == resources.ext_g_state.end() || !it->second.is_dictionary()) {
    return;
  }
  const Dictionary &dictionary = it->second.as_dictionary();
  GraphicsState::General &general = state.current().general;
  // Table 58's aliases for `w`/`J`/`j`/`M`/`d`. A producer that sets the line
  // width only here (Canva does) strokes at the initial width of 1 without
  // them.
  if (dictionary.has_value("LW") && dictionary.at("LW").is_real()) {
    general.line_width = dictionary.at("LW").as_real();
  }
  if (dictionary.has_value("LC") && dictionary.at("LC").is_integer()) {
    general.cap_style =
        static_cast<std::int32_t>(dictionary.at("LC").as_integer());
  }
  if (dictionary.has_value("LJ") && dictionary.at("LJ").is_integer()) {
    general.join_style =
        static_cast<std::int32_t>(dictionary.at("LJ").as_integer());
  }
  if (dictionary.has_value("ML") && dictionary.at("ML").is_real()) {
    general.miter_limit = dictionary.at("ML").as_real();
  }
  // `/D` is `[[array] phase]`, the two `d` operands in one array.
  if (dictionary.has_value("D") && dictionary.at("D").is_array()) {
    const Array &dash = dictionary.at("D").as_array();
    if (dash.size() == 2 && dash[0].is_array() && dash[1].is_real()) {
      general.dash = {dash[0].as_reals(), dash[1].as_real()};
    }
  }
  if (dictionary.has_value("ca") && dictionary.at("ca").is_real()) {
    general.fill_alpha = dictionary.at("ca").as_real();
  }
  if (dictionary.has_value("CA") && dictionary.at("CA").is_real()) {
    general.stroke_alpha = dictionary.at("CA").as_real();
  }
  if (dictionary.has_value("BM")) {
    const Object &bm = dictionary.at("BM");
    std::string mode;
    if (bm.is_name()) {
      mode = bm.as_name();
    } else if (bm.is_array()) {
      // An ordered fallback list: use the first name we support, so an
      // unrecognized vendor mode ahead of a standard one (e.g.
      // `[/VendorMode /Multiply]`) does not shadow the supported fallback.
      for (const Object &entry : bm.as_array()) {
        if (entry.is_name() && is_supported_blend_mode(entry.as_name())) {
          mode = entry.as_name();
          break;
        }
      }
    }
    if (mode == "Compatible") {
      mode = "Normal";
    }
    general.blend_mode = mode == "Normal" ? std::string{} : mode;
  }
  if (dictionary.has_value("SMask")) {
    const Object &smask = dictionary.at("SMask");
    if (smask.is_name() && smask.as_name() == "None") {
      general.soft_mask = nullptr; // explicit clear
    } else {
      // A mask dictionary: use the group resolved at parse time. A def we could
      // not resolve (missing/non-form `/G`) leaves the content unmasked.
      const auto mask_it = resources.ext_g_state_soft_mask.find(name);
      general.soft_mask = mask_it != resources.ext_g_state_soft_mask.end()
                              ? build_soft_mask(*mask_it->second, resources,
                                                state, logger, warned, active)
                              : nullptr;
    }
  }
}

/// Emit a path-painting element from the path accumulated in `state` and the
/// current paint state, then clear the path (as every painting operator does).
/// `close` first closes the current subpath (the `s`/`b`/`b*` variants).
void paint_path(std::vector<PageElement> &out, const Resources &resources,
                GraphicsState &state, const bool fill, const bool stroke,
                const bool even_odd, const bool close) {
  if (close) {
    state.path_close();
  }
  const GraphicsState::State &s = state.current();
  PathElement element;
  element.subpaths = state.path;
  // The path is painted under the clip in force *before* a pending `W`/`W*` is
  // installed (ISO 32000-1 8.5.4): snapshot the current clip, then commit.
  element.clip = s.clip;
  element.fill = fill;
  element.stroke = stroke;
  element.even_odd = even_odd;
  element.fill_color = s.other_color;
  element.stroke_color = s.stroke_color;
  element.fill_alpha = s.general.fill_alpha;
  element.stroke_alpha = s.general.stroke_alpha;
  element.blend_mode = s.general.blend_mode;
  element.soft_mask = s.general.soft_mask;
  // A `/Pattern`-coloured fill: resolve the pattern selected by `scn`. A
  // shading pattern (`/PatternType 2`) paints its gradient through the path;
  // its matrix maps shading space to the page's default user space (ISO 32000-1
  // 8.7.3.1). Other pattern types fall through to the plain fill colour.
  if (fill && !s.other_color.pattern.empty()) {
    if (const auto it = resources.pattern.find(s.other_color.pattern);
        it != resources.pattern.end() && it->second != nullptr) {
      const Pattern *pattern = it->second;
      if (pattern->type == Pattern::Type::shading &&
          pattern->shading != nullptr) {
        element.fill_shading = pattern->shading.get();
        element.shading_transform = pattern->matrix;
      } else if (pattern->type == Pattern::Type::tiling) {
        element.fill_pattern = pattern;
        element.pattern_transform = pattern->matrix;
      }
    }
  }
  // The stroke width and dash lengths are given in the CTM's space; fold the
  // CTM scale in so they live in the same user space as the geometry. Use the
  // area-preserving factor sqrt|det| (an anisotropic CTM can't be expressed as
  // a single SVG pen width; ISO 32000-1 8.4.3.2).
  const util::math::Transform2D &m = s.general.transform_matrix;
  const double scale = std::sqrt(std::abs(m.a * m.d - m.b * m.c));
  element.line_width = s.general.line_width * scale;
  element.line_cap = s.general.cap_style;
  element.line_join = s.general.join_style;
  element.miter_limit = s.general.miter_limit;
  element.dash_array.reserve(s.general.dash.array.size());
  for (const double on_off : s.general.dash.array) {
    element.dash_array.push_back(on_off * scale);
  }
  element.dash_phase = s.general.dash.phase * scale;
  // Construct the variant alternative in place: building a temporary variant
  // and move-constructing it (`push_back(std::move(element))`) trips a spurious
  // GCC 14 `-Wmaybe-uninitialized` on the string-bearing `ImageElement`
  // alternative while analyzing the union move, which `-Werror` makes fatal.
  out.emplace_back(std::in_place_type<PathElement>, std::move(element));
  // Install a pending `W`/`W*` now (it uses the just-painted path) so it scopes
  // the *following* content, then drop the path.
  state.commit_clip();
  state.clear_path();
}

/// Map an inline image's abbreviated dictionary key to its long form
/// (ISO 32000-1 Table 93), so the shared image path sees the same keys as an
/// image XObject. Unknown keys pass through unchanged.
const std::string &inline_image_long_key(const std::string &key) {
  static const std::unordered_map<std::string, std::string> map = {
      {"BPC", "BitsPerComponent"}, {"CS", "ColorSpace"}, {"D", "Decode"},
      {"DP", "DecodeParms"},       {"F", "Filter"},      {"H", "Height"},
      {"IM", "ImageMask"},         {"I", "Interpolate"}, {"W", "Width"}};
  const auto it = map.find(key);
  return it != map.end() ? it->second : key;
}

/// Rewrite an inline image dictionary's abbreviated keys to their long forms.
/// (Abbreviated *values* — the filter names and the `/CS` device names — are
/// understood by `pdf_filter` and `pdf_color` directly.)
Dictionary normalize_inline_image(const Dictionary &raw) {
  Dictionary result;
  for (const auto &[key, value] : raw) {
    result[inline_image_long_key(key)] = value;
  }
  return result;
}

/// Resolve an inline image's colour space. Inline content is self-contained (no
/// indirect references), so `resolve`/`load_stream` are inert; a bare name that
/// is not a device space is looked up in the page's `/ColorSpace` resources.
std::shared_ptr<ColorSpaceDef>
resolve_inline_color_space(const Object &color_space,
                           const Resources &resources) {
  if (color_space.is_null()) {
    return nullptr;
  }
  ColorSpaceContext context;
  context.resolve = [](const Object &o) { return o; };
  context.load_stream = [](const Object &) { return std::string{}; };
  context.named =
      [&resources](const std::string &name,
                   std::uint32_t) -> std::shared_ptr<ColorSpaceDef> {
    const auto it = resources.color_space.find(name);
    return it != resources.color_space.end() ? it->second : nullptr;
  };
  return parse_color_space(color_space, context);
}

/// Emit an `ImageElement` for an inline image (`BI`/`ID`/`EI`), whose operator
/// carries the dictionary and the raw bytes. Routed through the same emission
/// as an image XObject; an unsupported codec or colour space yields nothing.
void emit_inline_image(const GraphicsOperator &op, const Resources &resources,
                       GraphicsState &state, std::vector<PageElement> &out) {
  if (state.text_only || op.arguments.size() < 2 ||
      !op.arguments[0].is_dictionary() || !op.arguments[1].is_string()) {
    return;
  }
  const Dictionary dictionary =
      normalize_inline_image(op.arguments[0].as_dictionary());

  const std::int32_t width =
      image_integer(dictionary.get("Width"), 0).value_or(0);
  const std::int32_t height =
      image_integer(dictionary.get("Height"), 0).value_or(0);
  const std::vector<double> decode_array = dictionary.get("Decode").as_reals();

  // An inline `/ImageMask true` stencil: decode the 1-bpc bitmap and paint it
  // in the current fill colour, as for a stencil image XObject (ISO
  // 32000-1 8.9.7).
  if (dictionary.get("ImageMask").as_bool_opt().value_or(false)) {
    if (image_integer(dictionary.get("BitsPerComponent"), 1) != 1) {
      return; // a stencil mask has one bit per sample (8.9.6.2)
    }
    DecodeResult mask =
        decode(dictionary.get("Filter"), dictionary.get("DecodeParms"),
               op.arguments[1].as_string());
    if (mask.stopped_at_filter.has_value()) {
      return;
    }
    std::string png = encode_stencil_png(
        mask.data, width, height, color_to_rgb(state.current().other_color),
        decode_array);
    if (png.empty()) {
      return;
    }
    ImageElement image;
    image.transform = state.current().general.transform_matrix;
    image.clip = state.current().clip;
    image.data = std::move(png);
    image.mime = "image/png";
    image.alpha = state.current().general.fill_alpha;
    image.blend_mode = state.current().general.blend_mode;
    image.soft_mask = state.current().general.soft_mask;
    out.push_back(std::move(image));
    return;
  }

  const std::shared_ptr<ColorSpaceDef> color_space =
      resolve_inline_color_space(dictionary.get("ColorSpace"), resources);
  const std::int32_t bits_per_component =
      image_integer(dictionary.get("BitsPerComponent"), 8).value_or(0);

  std::optional<EncodedImage> encoded =
      encode_image(op.arguments[1].as_string(), dictionary.get("Filter"),
                   dictionary.get("DecodeParms"), width, height,
                   bits_per_component, color_space.get(), decode_array);
  if (!encoded.has_value()) {
    return;
  }

  ImageElement image;
  image.transform = state.current().general.transform_matrix;
  image.clip = state.current().clip;
  image.data = std::move(encoded->data);
  image.mime = std::move(encoded->mime);
  image.alpha = state.current().general.fill_alpha;
  image.blend_mode = state.current().general.blend_mode;
  image.soft_mask = state.current().general.soft_mask;
  out.push_back(std::move(image));
}

/// Emit a `ShadingElement` for the `sh` operator (ISO 32000-1 8.7.4.2): flood
/// the named `/Shading` over the current clip region. The shading is mapped to
/// user space by the CTM in force; unsupported shadings (parsed to nothing)
/// produce no element.
void emit_shading(const GraphicsOperator &op, const Resources &resources,
                  GraphicsState &state, std::vector<PageElement> &out) {
  if (op.arguments.empty() || !op.arguments.at(0).is_name()) {
    return;
  }
  const auto it = resources.shading.find(op.arguments.at(0).as_name());
  if (it == resources.shading.end() || it->second == nullptr) {
    return;
  }
  ShadingElement element;
  element.shading = it->second.get();
  element.transform = state.current().general.transform_matrix;
  element.clip = state.current().clip;
  element.alpha = state.current().general.fill_alpha;
  element.blend_mode = state.current().general.blend_mode;
  element.soft_mask = state.current().general.soft_mask;
  out.push_back(std::move(element));
}

/// Open a marked-content sequence (`BMC`/`BDC`), recording its `/ActualText`
/// when one is present. `BDC`'s property list is either an inline dictionary or
/// a name into the `/Properties` resource subdictionary (ISO 32000-1 14.6.1).
void begin_marked_content(const GraphicsOperator &op,
                          const Resources &resources,
                          MarkedContentStack &marked) {
  MarkedContent entry;
  if (op.type == GraphicsOperatorType::begin_marked_content_seq_props &&
      op.arguments.size() >= 2) {
    const Object &props = op.arguments.at(1);
    if (props.is_dictionary()) {
      entry.actual_text = actual_text(props.as_dictionary());
    } else if (props.is_name()) {
      if (const auto it = resources.properties.find(props.as_name());
          it != resources.properties.end() && it->second.is_dictionary()) {
        entry.actual_text = actual_text(it->second.as_dictionary());
      }
    }
  }
  marked.push_back(std::move(entry));
}

/// Invoke the XObject `Do` names (ISO 32000-1 8.10.1): an image emits an
/// `ImageElement`; a form runs inside a `ContentScope` with its `/Matrix`
/// concatenated, clipped to its `/BBox` and scoped to its own `/Resources`.
/// Unknown subtypes and forms already on the render stack are skipped.
void invoke_x_object(const std::string &name, const Resources &resources,
                     GraphicsState &state, std::vector<PageElement> &out,
                     const Logger &logger, std::set<std::string> &warned,
                     ActiveForms &active, MarkedContentStack &marked,
                     std::optional<Pen> &pen) {
  const auto it = resources.x_object.find(name);
  if (it == resources.x_object.end()) {
    if (warned.insert("xobject:" + name).second) {
      ODR_WARNING(logger, "pdf: unknown XObject resource '" + name + "'");
    }
    return;
  }

  const XObject *x_object = it->second;
  if (x_object->subtype == XObject::Subtype::image) {
    if (state.text_only) {
      return;
    }
    const ImageContent &content = x_object->image();
    // An image is placed by the CTM in effect (its unit square maps to user
    // space), under the current clip.
    ImageElement image;
    image.transform = state.current().general.transform_matrix;
    image.clip = state.current().clip;
    if (content.stencil_mask) {
      // A 1-bpc stencil painted in the current fill colour (resolved here, not
      // at parse time, since the colour lives in the graphics state).
      std::string png = encode_stencil_png(
          content.stencil_samples, content.stencil_width,
          content.stencil_height, color_to_rgb(state.current().other_color),
          content.stencil_decode);
      if (png.empty()) {
        return;
      }
      image.data = std::move(png);
      image.mime = "image/png";
    } else if (!content.data.empty()) {
      // A normal image: bytes ready for the browser (JPEG pass-through or a
      // PNG-encoded raster). Codecs we cannot hand off carry none, so skip.
      image.data = content.data;
      image.mime = content.mime;
      image.alpha_mask = content.alpha;
      // memoized per document, so its address identifies a repeat
      image.source = x_object;
    } else {
      return;
    }
    image.alpha = state.current().general.fill_alpha;
    image.blend_mode = state.current().general.blend_mode;
    image.soft_mask = state.current().general.soft_mask;
    out.push_back(std::move(image));
    return;
  }
  if (x_object->subtype != XObject::Subtype::form) {
    return; // unknown subtypes are inexecutable
  }
  const ActiveFormScope active_scope(active, x_object);
  if (!active_scope.entered()) {
    ODR_WARNING(logger, "pdf: cyclic form XObject invocation, skipping");
    return; // already on the render stack
  }

  // A transparency group composites as a unit, and only then takes the alpha /
  // blend / mask in force at invocation (ISO 32000-1 11.6.6) — not each
  // interior painting, which the group's own content may reset. So snapshot
  // them here and isolate them inside the group.
  const GraphicsState::General &invoke_general = state.current().general;
  const bool group = x_object->transparency_group;
  const double group_alpha = group ? invoke_general.fill_alpha : 1.0;
  const std::string group_blend = group ? invoke_general.blend_mode : "";
  const std::shared_ptr<const SoftMask> group_mask =
      group ? invoke_general.soft_mask : nullptr;
  // Only a group carrying a non-trivial parameter needs to be painted as a unit
  // (a `GroupElement`); otherwise its content inlines like any other form's.
  const bool group_unit =
      group && (group_alpha < 1.0 || !group_blend.empty() || group_mask);

  // A group painted as a unit collects its content into its own child list; a
  // plain form appends straight to the page stream.
  std::vector<PageElement> group_out;
  {
    // Scoped like `q`/`Q`, but pinned: the form's own `q`/`Q` cannot escape it.
    const GraphicsState::ContentScope content_scope(state);
    state.concat_matrix(x_object->matrix);
    if (group_unit) {
      // Isolate the group-level parameters so interior paintings are relative
      // to the group; they are applied once to the composited group (below),
      // not inherited by each interior element as well.
      GraphicsState::General &inner = state.current().general;
      inner.fill_alpha = 1.0;
      inner.stroke_alpha = 1.0;
      inner.blend_mode.clear();
      inner.soft_mask = nullptr;
    }
    // `/BBox` clips the form's content to its bounding box (ISO 32000-1
    // 8.10.2), mapped through the (now form-matrix-concatenated) CTM. Scoped by
    // the surrounding content scope.
    if (x_object->bbox.has_value()) {
      const std::array<double, 4> &b = *x_object->bbox;
      state.clip_bounding_box(b[0], b[1], b[2], b[3]);
    }
    const Resources &scope =
        x_object->resources != nullptr ? *x_object->resources : resources;
    std::vector<PageElement> &sink = group_unit ? group_out : out;
    run_content(x_object->content, scope, state, sink, logger, warned, active,
                marked, pen);
  }

  if (group_unit) {
    auto children = std::make_shared<GroupChildren>();
    children->elements = std::move(group_out);
    GroupElement element;
    element.children = std::move(children);
    element.alpha = group_alpha;
    element.blend_mode = group_blend;
    element.soft_mask = group_mask;
    out.push_back(std::move(element));
  }
}

std::shared_ptr<const SoftMask>
build_soft_mask(const SoftMaskDef &def, const Resources &resources,
                GraphicsState &state, const Logger &logger,
                std::set<std::string> &warned, ActiveForms &active) {
  if (def.group == nullptr) {
    return nullptr;
  }
  // Bound nesting: a mask group may itself set soft masks (ISO 32000-1
  // 11.6.5.2).
  if (state.soft_mask_depth >= 4) {
    return nullptr;
  }
  // Cycle guard shared with form invocation: a group referencing itself (or a
  // form already on the render stack) renders nothing rather than recursing.
  const ActiveFormScope active_scope(active, def.group);
  if (!active_scope.entered()) {
    return nullptr;
  }

  auto mask = std::make_shared<SoftMask>();
  mask->type = def.type == SoftMaskDef::Type::alpha
                   ? SoftMask::Type::alpha
                   : SoftMask::Type::luminosity;
  // The `/BC` backdrop, in the group's colour space; convert the common
  // 1/3/4-component device forms to RGB (the renderer floods it behind the
  // group, so a luminosity mask is masked-out where the group paints nothing).
  GraphicsState::Color backdrop;
  if (def.backdrop.size() == 1) {
    backdrop.space = ColorSpace::device_grey;
    backdrop.grey = def.backdrop[0];
    mask->backdrop = color_to_rgb(backdrop);
  } else if (def.backdrop.size() == 3) {
    backdrop.space = ColorSpace::device_rgb;
    backdrop.rgb = {def.backdrop[0], def.backdrop[1], def.backdrop[2]};
    mask->backdrop = color_to_rgb(backdrop);
  } else if (def.backdrop.size() == 4) {
    backdrop.space = ColorSpace::device_cmyk;
    backdrop.cmyk = {def.backdrop[0], def.backdrop[1], def.backdrop[2],
                     def.backdrop[3]};
    mask->backdrop = color_to_rgb(backdrop);
  }

  // Render the group at the establishment CTM (the CTM in force when `gs` set
  // the mask), with the group `/Matrix` concatenated and `/BBox` clipped — as a
  // form invocation does, but into a fresh sub-state so the mask content does
  // not inherit the caller's colours/alpha/mask (11.6.5.2).
  GraphicsState sub;
  sub.soft_mask_depth = state.soft_mask_depth + 1;
  sub.text_only = state.text_only;
  sub.current().general.transform_matrix =
      state.current().general.transform_matrix;
  sub.concat_matrix(def.group->matrix);
  if (def.group->bbox.has_value()) {
    const std::array<double, 4> &b = *def.group->bbox;
    sub.clip_bounding_box(b[0], b[1], b[2], b[3]);
  }
  const Resources &scope =
      def.group->resources != nullptr ? *def.group->resources : resources;
  MarkedContentStack marked;
  std::optional<Pen> pen;
  run_content(def.group->content, scope, sub, mask->group, logger, warned,
              active, marked, pen);

  return mask;
}

/// Show text in a Type3 font (ISO 32000-1 9.6.5): emit the selectable run via
/// `show` (flagged to paint nothing), then replay the per-glyph advance,
/// running each code's char proc at `/FontMatrix` x size x `Tm` x CTM so the
/// glyphs paint as ordinary elements. Depth-guarded, since a char proc may
/// itself show Type3 text.
void show_type3(std::vector<PageElement> &out, const Resources &resources,
                GraphicsState &state, const Logger &logger,
                std::set<std::string> &warned, ActiveForms &active,
                MarkedContentStack &marked, std::optional<Pen> &pen,
                const std::string &codes, Font *font, const Type3Data &type3) {
  // `show` advances the text matrix by the whole segment; snapshot `Tm` so the
  // per-glyph loop below can replay the advance to place each char proc.
  const util::math::Transform2D saved_matrix = state.current().text.matrix;
  show(out, state, marked, pen, codes, font, /*render_as_graphics=*/true);

  // Rendering modes that paint nothing — invisible (`3 Tr`) and clip-only
  // (`7 Tr`) — must not paint the glyph graphics either (ISO 32000-1
  // Table 106). The selectable text element is already emitted by `show`
  // above; running the char procs would draw the glyphs visibly.
  const TextRenderingMode mode = state.current().text.rendering_mode;
  if (mode == TextRenderingMode::invisible || mode == TextRenderingMode::clip) {
    return;
  }

  if (type3.char_procs.empty() || state.type3_depth > 8) {
    return; // nothing to draw, or pathological Type3 recursion
  }
  const Type3DepthScope depth_scope(state);
  state.current().text.matrix = saved_matrix;

  const auto [advances, total] =
      segment_advances(state.current().text, *font, codes);
  std::size_t i = 0;
  for (const std::uint32_t code : font->codes(codes)) {
    const double advance = i < advances.size() ? advances[i] : 0.0;
    ++i;

    const std::string_view name =
        font->encoding.has_value()
            ? font->encoding->glyph_name(static_cast<std::uint8_t>(code))
            : std::string_view{};
    const auto it = name.empty() ? type3.char_procs.end()
                                 : type3.char_procs.find(std::string(name));
    if (it != type3.char_procs.end()) {
      const auto &current = state.current();
      const GraphicsState::Text &text = current.text;
      // glyph space -> user space = /FontMatrix x [size params] x Tm x CTM.
      const util::math::Transform2D size_params =
          util::math::Transform2D::scaling_translation(
              text.size * text.horizontal_scaling / 100.0, text.size, 0,
              text.rise);
      const util::math::Transform2D glyph_to_user =
          type3.font_matrix * size_params * text.matrix *
          current.general.transform_matrix;
      const Resources &scope =
          type3.resources != nullptr ? *type3.resources : resources;

      // Scoped like `q`/`Q`, but pinned: the char proc's own `q`/`Q` cannot
      // escape it and disturb the text state driving the glyph loop.
      const GraphicsState::ContentScope content_scope(state);
      state.current().general.transform_matrix = glyph_to_user;
      std::optional<Pen> inner_pen;
      run_content(it->second, scope, state, out, logger, warned, active, marked,
                  inner_pen);
    }
    state.advance_text(advance, 0);
  }
}

void run_content(const std::string &content, const Resources &resources,
                 GraphicsState &state, std::vector<PageElement> &out,
                 const Logger &logger, std::set<std::string> &warned,
                 ActiveForms &active, MarkedContentStack &marked,
                 std::optional<Pen> &pen) {
  std::istringstream ss(content);
  GraphicsOperatorParser parser(ss, logger);
  const std::size_t marked_depth = marked.size();

  // Route a shown string through the Type3 char-proc renderer or the normal
  // text path, by the font kind.
  const auto show_run = [&](const std::string &codes, Font *font) {
    if (font != nullptr && font->type3.has_value()) {
      show_type3(out, resources, state, logger, warned, active, marked, pen,
                 codes, font, *font->type3);
    } else {
      show(out, state, marked, pen, codes, font);
    }
  };

  while (!ss.eof()) {
    const std::streamoff position = ss.tellg();
    // an operator that does not read or whose operands do not fit is skipped,
    // as in pdf.js
    try {
      const GraphicsOperator op = parser.read_operator();
      state.execute(op);

      switch (op.type) {
      case GraphicsOperatorType::show_text:
      case GraphicsOperatorType::show_text_next_line: { // Tj, '
        Font *font =
            lookup_font(resources, state.current().text.font, logger, warned);
        show_run(op.arguments.at(0).as_string(), font);
      } break;
      case GraphicsOperatorType::show_text_manual_spacing: { // TJ
        Font *font =
            lookup_font(resources, state.current().text.font, logger, warned);
        for (const Object &item : op.arguments.at(0).as_array()) {
          if (item.is_string()) {
            show_run(item.as_string(), font);
          } else if (item.is_real()) {
            const GraphicsState::Text &text = state.current().text;
            // a number translates the next glyph left by adj/1000 text-space
            // units, scaled by the font size and horizontal scaling (9.4.3).
            const double adjust = -item.as_real() / 1000.0 * text.size *
                                  (text.horizontal_scaling / 100.0);
            state.advance_text(adjust, 0);
          }
        }
      } break;
      case GraphicsOperatorType::show_text_next_line_set_spacing: { // "
        Font *font =
            lookup_font(resources, state.current().text.font, logger, warned);
        show_run(op.arguments.at(2).as_string(), font);
      } break;
      case GraphicsOperatorType::draw_object: // Do
        invoke_x_object(op.arguments.at(0).as_string(), resources, state, out,
                        logger, warned, active, marked, pen);
        break;
      case GraphicsOperatorType::begin_inline_image_data: // BI … ID … EI
        emit_inline_image(op, resources, state, out);
        break;

      case GraphicsOperatorType::stroke: // S
        paint_path(out, resources, state, false, true, false, false);
        break;
      case GraphicsOperatorType::close_stroke: // s
        paint_path(out, resources, state, false, true, false, true);
        break;
      case GraphicsOperatorType::fill_nonzero: // f, F
        paint_path(out, resources, state, true, false, false, false);
        break;
      case GraphicsOperatorType::fill_evenodd: // f*
        paint_path(out, resources, state, true, false, true, false);
        break;
      case GraphicsOperatorType::fill_nonzero_stroke: // B
        paint_path(out, resources, state, true, true, false, false);
        break;
      case GraphicsOperatorType::fill_evenodd_stroke: // B*
        paint_path(out, resources, state, true, true, true, false);
        break;
      case GraphicsOperatorType::close_fill_nonzero_stroke: // b
        paint_path(out, resources, state, true, true, false, true);
        break;
      case GraphicsOperatorType::close_fill_evenodd_stroke: // b*
        paint_path(out, resources, state, true, true, true, true);
        break;
      case GraphicsOperatorType::set_clipping_path_shading: // sh
        emit_shading(op, resources, state, out);
        break;
      case GraphicsOperatorType::end_path: // n
        // Path painted with no marks — its only role is to install a pending
        // `W`/`W*` clip (ISO 32000-1 8.5.4); commit it, then discard the
        // geometry.
        state.commit_clip();
        state.clear_path();
        break;

      // Colour-space and general-colour operators are resolved here (not in
      // `GraphicsState::execute`) because they consult the `/ColorSpace`
      // resources. The device colour operators stay in `execute`.
      case GraphicsOperatorType::set_other_color_space: // cs
        if (!op.arguments.empty()) {
          set_color_space(state.current().other_color,
                          op.arguments.at(0).as_string(), resources);
        }
        break;
      case GraphicsOperatorType::set_stroke_color_space: // CS
        if (!op.arguments.empty()) {
          set_color_space(state.current().stroke_color,
                          op.arguments.at(0).as_string(), resources);
        }
        break;
      case GraphicsOperatorType::set_other_color:      // sc
      case GraphicsOperatorType::set_other_color_name: // scn
        set_color(state.current().other_color, op);
        break;
      case GraphicsOperatorType::set_stroke_color:      // SC
      case GraphicsOperatorType::set_stroke_color_name: // SCN
        set_color(state.current().stroke_color, op);
        break;

      // `gs` names an `/ExtGState` dict; resolve it here (not in
      // `GraphicsState::execute`) because it consults the `/ExtGState`
      // resources. `execute` has already recorded the name.
      case GraphicsOperatorType::set_graphics_state_parameters: // gs
        if (!op.arguments.empty() && op.arguments.at(0).is_name()) {
          apply_ext_g_state(op.arguments.at(0).as_name(), resources, state,
                            logger, warned, active);
        }
        break;

      case GraphicsOperatorType::begin_marked_content_seq:       // BMC
      case GraphicsOperatorType::begin_marked_content_seq_props: // BDC
        begin_marked_content(op, resources, marked);
        break;
      case GraphicsOperatorType::end_marked_content_seq: // EMC
        if (marked.size() > marked_depth) {
          marked.pop_back();
        }
        break;
      default:
        break;
      }
    } catch (const std::bad_alloc &) {
      throw;
    } catch (const std::exception &e) {
      ODR_WARNING(logger, "pdf: skipping a malformed content stream operator: "
                              << e.what());
      // one that read nothing would come up again
      if (ss.good() && ss.tellg() == position) {
        ss.ignore();
      }
    }
  }
  marked.resize(marked_depth);
}

} // namespace

} // namespace odr::internal::pdf

namespace odr::internal {

std::vector<pdf::PageElement> pdf::extract_page(const std::string &content,
                                                const Resources &resources,
                                                const Logger &logger,
                                                const bool text_only) {
  std::vector<PageElement> result;
  std::set<std::string> warned;
  ActiveForms active;
  MarkedContentStack marked;
  std::optional<Pen> pen;
  GraphicsState state;
  state.text_only = text_only;

  run_content(content, resources, state, result, logger, warned, active, marked,
              pen);

  return result;
}

std::vector<pdf::PageElement>
pdf::extract_annotation(const Annotation &annotation, const Logger &logger,
                        const bool text_only) {
  if (annotation.appearance == nullptr) {
    return {};
  }
  const XObject &appearance = *annotation.appearance;

  std::vector<PageElement> result;
  std::set<std::string> warned;
  ActiveForms active;
  MarkedContentStack marked;
  std::optional<Pen> pen;
  GraphicsState state;
  state.text_only = text_only;

  // A form invocation with no enclosing content: the fit-to-`/Rect` matrix,
  // then the form's own `/Matrix`, then its `/BBox` clip. The appearance joins
  // the active set so a `Do` back to it is caught like any other cycle.
  active.insert(&appearance);
  state.concat_matrix(annotation.appearance_transform);
  state.concat_matrix(appearance.matrix);
  if (appearance.bbox.has_value()) {
    const std::array<double, 4> &box = *appearance.bbox;
    state.clip_bounding_box(box[0], box[1], box[2], box[3]);
  }

  const Resources fallback;
  run_content(appearance.content,
              appearance.resources != nullptr ? *appearance.resources
                                              : fallback,
              state, result, logger, warned, active, marked, pen);

  // `/CA` applies to the appearance as a whole (12.5.2), so it composites as a
  // group; folding it onto each element would show the overlaps through.
  if (annotation.appearance_alpha < 1 && !result.empty()) {
    auto children = std::make_shared<GroupChildren>();
    children->elements = std::move(result);
    GroupElement group;
    group.children = std::move(children);
    group.alpha = annotation.appearance_alpha;
    return {PageElement{std::move(group)}};
  }
  return result;
}

std::vector<pdf::TextElement>
pdf::text_elements(std::vector<PageElement> elements) {
  std::vector<TextElement> result;
  for (PageElement &element : elements) {
    if (auto *text = std::get_if<TextElement>(&element)) {
      result.push_back(std::move(*text));
    } else if (const auto *group = std::get_if<GroupElement>(&element);
               group != nullptr && group->children != nullptr) {
      // shared and const, so copied
      std::ranges::move(text_elements(group->children->elements),
                        std::back_inserter(result));
    }
  }
  return result;
}

std::vector<pdf::TextElement> pdf::extract_text(const std::string &content,
                                                const Resources &resources,
                                                const Logger &logger) {
  return text_elements(
      extract_page(content, resources, logger, /*text_only=*/true));
}

} // namespace odr::internal
