#include <odr/internal/odf/odf_document.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/sheet_position.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/blank_slide_layouts.hpp>
#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/image_description.hpp>
#include <odr/internal/common/page_anchor.hpp>
#include <odr/internal/common/sheet_dependencies.hpp>
#include <odr/internal/common/sheet_edits.hpp>
#include <odr/internal/common/table_cursor.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/formula/formula_value.hpp>
#include <odr/internal/number_format/number_format.hpp>
#include <odr/internal/odf/odf_chart.hpp>
#include <odr/internal/odf/odf_crypto.hpp>
#include <odr/internal/odf/odf_element_registry.hpp>
#include <odr/internal/odf/odf_geometry.hpp>
#include <odr/internal/odf/odf_list.hpp>
#include <odr/internal/odf/odf_manifest.hpp>
#include <odr/internal/odf/odf_number_format.hpp>
#include <odr/internal/odf/odf_parser.hpp>
#include <odr/internal/odf/odf_sheet_references.hpp>
#include <odr/internal/odf/odf_slide_layout.hpp>
#include <odr/internal/odf/odf_table.hpp>
#include <odr/internal/odf/odf_white_space.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/xml/xml_tree_edit.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <mutex>
#include <ostream>
#include <ranges>
#include <span>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <fmt/format.h>

namespace odr::internal::odf {

namespace {
EngineAdapters create_adapters(Document &document, ElementRegistry &registry);
std::string read_generator(pugi::xml_node content_root,
                           const abstract::ReadableFilesystem *files);
bool gradient_angles_in_tenths(std::string_view office_version,
                               std::string_view generator);

/// The page of the master @p master_id in centimetres, else the built-in page.
std::pair<double, double> page_size(const abstract::ElementView &adapter,
                                    const ElementIdentifier master_id) {
  const auto centimetres = [](const std::optional<Measure> &length,
                              const double fallback) {
    if (!length.has_value() ||
        length->unit().dimension() != Dimension::length) {
      return fallback;
    }
    return length->magnitude_in(KnownUnit::centimetre);
  };
  const abstract::MasterPageView *master = adapter.master_page_view(master_id);
  const PageLayout page = master == nullptr
                              ? PageLayout()
                              : master->master_page_page_layout(master_id);
  return {centimetres(page.width, blank_slide_width / 100.0),
          centimetres(page.height, blank_slide_height / 100.0)};
}

} // namespace

Document::Document(const FileType file_type, const DocumentType document_type,
                   std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : internal::Document(file_type, document_type, std::move(files),
                         encryption_state, std::move(archive)) {
  m_content_xml = parse_xml(*m_files, AbsPath("/content.xml"));

  if (m_files->exists(AbsPath("/styles.xml"))) {
    m_styles_xml = parse_xml(*m_files, AbsPath("/styles.xml"));
  }

  init_(m_content_xml.document_element(), m_styles_xml.document_element());
}

Document::Document(const FileType file_type, const DocumentType document_type,
                   pugi::xml_document flat_xml)
    : internal::Document(file_type, document_type, nullptr),
      m_content_xml{std::move(flat_xml)} {
  // content and styles live under the one root
  init_(m_content_xml.document_element(), m_content_xml.document_element());
}

void Document::init_(const pugi::xml_node content_root,
                     const pugi::xml_node styles_root) {
  fill_placeholders(body_content(content_root));
  m_root_element = parse_tree(m_element_registry, body_content(content_root));

  m_styles_root = styles_root;
  m_generator = read_generator(content_root, m_files.get());
  m_style_registry = StyleRegistry(
      *this, content_root, styles_root,
      gradient_angles_in_tenths(
          content_root.attribute("office:version").value(), m_generator));

  renumber_lists();

  set_adapters_(create_adapters(*this, m_element_registry));
  load_layouts_(body_content(content_root));
}

void Document::load_layouts_(const pugi::xml_node body) {
  const std::string_view kind = body.name();
  const ElementIdentifier master_id = m_style_registry.first_master_page();
  if ((kind != "office:presentation" && kind != "office:drawing") ||
      master_id == null_element_id) {
    return;
  }
  const std::string master = m_element_registry.element_at(master_id)
                                 .node.attribute("style:name")
                                 .value();
  const pugi::xml_node styles = m_styles_root.child("office:styles");

  pugi::xml_node root = m_layouts_xml.append_child("office:document");
  const pugi::xml_node automatic_styles =
      root.append_child("office:automatic-styles");
  const pugi::xml_node builtin_styles = root.append_child("office:styles");
  pugi::xml_node pages = root.append_child(body.name());

  if (kind == "office:presentation") {
    const auto [width, height] = page_size(*element_view(), master_id);
    for (const SlideLayoutSource &source : list_slide_layouts(styles)) {
      const pugi::xml_node layout =
          source.node ? source.node
                      : write_slide_layout(builtin_styles, *source.builtin,
                                           width, height);
      pugi::xml_node page = pages.append_child("draw:page");
      write_slide(page, source.name, master, layout, styles);
      if (source.usual && !m_usual_slide_layout.has_value()) {
        m_usual_slide_layout =
            static_cast<std::uint32_t>(m_slide_layouts.size());
      }
      m_slide_layouts.push_back(
          {.slide = parse_slide_tree(m_element_registry, page),
           .node = source.node,
           .builtin = source.builtin});
    }
  }

  pugi::xml_node page = pages.append_child("draw:page");
  page.append_attribute("draw:master-page-name").set_value(master.c_str());
  write_text_box(page.append_child("draw:frame"),
                 m_style_registry.create_text_box_style(automatic_styles),
                 Measure("0cm"), Measure("0cm"), Measure("0cm"),
                 Measure("0cm"));
  m_text_box_layout =
      m_element_registry.element_at(parse_slide_tree(m_element_registry, page))
          .first_child_id;
}

std::vector<ElementIdentifier> Document::slide_layouts() const {
  return std::ranges::to<std::vector<ElementIdentifier>>(
      std::views::transform(m_slide_layouts, &SlideLayout::slide));
}

std::optional<std::uint32_t> Document::usual_slide_layout() const {
  return m_usual_slide_layout;
}

ElementIdentifier Document::text_box_layout() const {
  return m_text_box_layout;
}

pugi::xml_node Document::slide_layout_node(const std::size_t index,
                                           const double width,
                                           const double height) {
  SlideLayout &layout = m_slide_layouts.at(index);
  if (!layout.node) {
    layout.node = write_slide_layout(m_styles_root.child("office:styles"),
                                     *layout.builtin, width, height);
  }
  return layout.node;
}

pugi::xml_node Document::styles_root() const { return m_styles_root; }

ElementRegistry &Document::element_registry() { return m_element_registry; }

StyleRegistry &Document::style_registry() { return m_style_registry; }

const ElementRegistry &Document::element_registry() const {
  return m_element_registry;
}

void Document::renumber_lists() {
  resolve_list_numbering(m_element_registry, m_style_registry, m_root_element);
  // a header or footer numbers its lists of its own
  for (const auto &[_, master_page_id] : m_style_registry.master_pages()) {
    resolve_list_numbering(m_element_registry, m_style_registry,
                           master_page_id);
  }
}

const StyleRegistry &Document::style_registry() const {
  return m_style_registry;
}

bool Document::is_editable() const noexcept { return true; }

namespace {

/// Seconds of a SMIL clock value, `1.5s`, `500ms` or `1.5`; none for anything
/// else, such as `indefinite`.
std::optional<double> smil_seconds(std::string_view value) {
  double scale = 1;
  if (value.ends_with("ms")) {
    value.remove_suffix(2);
    scale = 0.001;
  } else if (value.ends_with('s')) {
    value.remove_suffix(1);
  }
  const std::optional<double> number = util::number::parse(value);
  return number.has_value() ? std::optional(*number * scale) : std::nullopt;
}

/// Seconds of an ISO 8601 duration of hours, minutes and seconds, `PT5S` or
/// `PT00H01M30S`.
std::optional<double> iso_seconds(std::string_view value) {
  if (!value.starts_with("PT")) {
    return std::nullopt;
  }
  value.remove_prefix(2);
  double result = 0;
  while (!value.empty()) {
    const std::size_t unit = value.find_first_of("HMS");
    if (unit == std::string_view::npos || unit == 0) {
      return std::nullopt;
    }
    const std::optional<double> number =
        util::number::parse(value.substr(0, unit));
    if (!number.has_value()) {
      return std::nullopt;
    }
    result += *number * (value[unit] == 'H'   ? 3600
                         : value[unit] == 'M' ? 60
                                              : 1);
    value.remove_prefix(unit + 1);
  }
  return result;
}

/// The blades of a `pinWheelWipe` of the `smil:subtype` @p subtype; SMIL's
/// default, `twoBladeVertical`, for what is not stated or not played.
std::uint32_t wheel_blades(const std::string_view subtype) {
  return subtype.starts_with("one")     ? 1
         : subtype.starts_with("three") ? 3
         : subtype.starts_with("four")  ? 4
         : subtype.starts_with("eight") ? 8
                                        : 2;
}

/// What the drawing page style @p properties and the page's
/// `anim:transitionFilter` @p filter, which states the exact duration, say.
std::optional<SlideTransition> read_transition(const pugi::xml_node properties,
                                               const pugi::xml_node filter) {
  const std::string_view type = properties.attribute("smil:type").value();
  const bool automatic =
      std::string_view(
          properties.attribute("presentation:transition-type").value()) ==
      "automatic";
  if (type.empty() && !automatic) {
    return std::nullopt;
  }

  const std::string_view speed =
      properties.attribute("presentation:transition-speed").value();
  const double duration = smil_seconds(filter.attribute("smil:dur").value())
                              .value_or(speed == "slow"   ? 1
                                        : speed == "fast" ? 0.5
                                                          : 0.75);

  const std::string_view subtype = properties.attribute("smil:subtype").value();
  SlideTransitionEffect effect = SlideTransitionEffect::cut;
  if (!type.empty()) {
    if (type == "pushWipe") {
      effect = SlideTransitionEffect::push;
    } else if (type == "barWipe") {
      effect = SlideTransitionEffect::wipe;
    } else if (type == "slideWipe") {
      effect = SlideTransitionEffect::cover;
    } else if (type == "barnDoorWipe") {
      effect = SlideTransitionEffect::split;
    } else if (type == "zoom") {
      effect = SlideTransitionEffect::zoom;
    } else if (type == "irisWipe") {
      effect = subtype == "diamond" ? SlideTransitionEffect::diamond
                                    : SlideTransitionEffect::box;
    } else if (type == "ellipseWipe") {
      effect = SlideTransitionEffect::circle;
    } else if (type == "pinWheelWipe") {
      effect = SlideTransitionEffect::wheel;
    } else if (type == "fanWipe") {
      effect = SlideTransitionEffect::wedge;
    } else {
      // a fade, and every effect a browser is not asked to draw
      effect = SlideTransitionEffect::fade;
    }
  }

  const bool reverse =
      std::string_view(properties.attribute("smil:direction").value()) ==
      "reverse";
  if (effect == SlideTransitionEffect::cover && reverse) {
    effect = SlideTransitionEffect::uncover;
  }

  SlideTransition result(effect, duration);
  if (effect == SlideTransitionEffect::wheel) {
    result = result.with_blades(wheel_blades(subtype));
  }
  if (automatic) {
    result = result.with_advance_after(
        iso_seconds(properties.attribute("presentation:duration").value())
            .value_or(0));
  }
  if (effect == SlideTransitionEffect::push ||
      effect == SlideTransitionEffect::wipe ||
      effect == SlideTransitionEffect::cover ||
      effect == SlideTransitionEffect::uncover) {
    // the subtype names where the motion comes from; reversed, where it goes
    MotionDirection direction = MotionDirection::left;
    if (subtype == "fromLeft" || subtype == "leftToRight") {
      direction = MotionDirection::right;
    } else if (subtype == "fromTop" || subtype == "topToBottom") {
      direction = MotionDirection::down;
    } else if (subtype == "fromBottom") {
      direction = MotionDirection::up;
    }
    if (reverse) {
      constexpr std::array opposite{MotionDirection::right,
                                    MotionDirection::left,
                                    MotionDirection::down, MotionDirection::up};
      direction = opposite[static_cast<std::size_t>(direction)];
    }
    result = result.with_direction(direction);
  } else if (reverse) {
    result = result.with_reverse();
  }
  return result;
}

} // namespace

namespace {

/// A build as the `anim:par` tree states it, its target still an id.
struct ReadAnimation {
  std::uint32_t step{0};
  AnimationKind kind{AnimationKind::entrance};
  AnimationEffect effect{AnimationEffect::appear};
  std::optional<MotionDirection> direction;
  double delay{0};
  double duration{0};
  std::string_view target;
};

/// The build @p effect, an `anim:par` with a `presentation:preset-class`,
/// which starts @p delay seconds into step @p step.
std::optional<ReadAnimation> read_animation(const pugi::xml_node effect,
                                            const std::uint32_t step,
                                            const double delay) {
  ReadAnimation result;
  result.step = step;
  result.delay =
      delay + smil_seconds(effect.attribute("smil:begin").value()).value_or(0);

  const std::string_view preset_class =
      effect.attribute("presentation:preset-class").value();
  result.kind = preset_class == "entrance" ? AnimationKind::entrance
                : preset_class == "exit"   ? AnimationKind::exit
                                           : AnimationKind::emphasis;
  const std::string_view preset =
      effect.attribute("presentation:preset-id").value();
  if (result.kind != AnimationKind::emphasis) {
    // `ooo-entrance-fade-in-and-zoom` zooms
    if (preset.contains("zoom")) {
      result.effect = AnimationEffect::zoom;
    } else if (preset.contains("fade")) {
      result.effect = AnimationEffect::fade;
    } else if (preset.contains("fly")) {
      result.effect = AnimationEffect::fly;
    } else if (preset.contains("wipe")) {
      result.effect = AnimationEffect::wipe;
    } else if (preset.contains("split")) {
      result.effect = AnimationEffect::split;
    }
  }
  if (result.effect == AnimationEffect::fly ||
      result.effect == AnimationEffect::wipe) {
    // the sub-type names the side it comes in from or goes out to
    const std::string_view side =
        effect.attribute("presentation:preset-sub-type").value();
    const bool entrance = result.kind == AnimationKind::entrance;
    if (side.contains("top")) {
      result.direction = entrance ? MotionDirection::down : MotionDirection::up;
    } else if (side.contains("right")) {
      result.direction =
          entrance ? MotionDirection::left : MotionDirection::right;
    } else if (side.contains("bottom")) {
      result.direction = entrance ? MotionDirection::up : MotionDirection::down;
    } else if (side.contains("left")) {
      result.direction =
          entrance ? MotionDirection::right : MotionDirection::left;
    }
  }
  // the effect lasts until its last part ends
  for (const pugi::xml_node part : effect.children()) {
    if (result.target.empty()) {
      result.target = part.attribute("smil:targetElement").value();
    }
    result.duration = std::max(
        result.duration,
        smil_seconds(part.attribute("smil:begin").value()).value_or(0) +
            smil_seconds(part.attribute("smil:dur").value()).value_or(0));
  }
  if (result.target.empty()) {
    return std::nullopt;
  }
  return result;
}

/// The builds of @p page's main sequence in the order they play. A group
/// that begins on `next` is a step; one that begins at a time plays in the
/// step it follows. LibreOffice writes each sub-group's begin with the
/// durations before it already added.
std::vector<ReadAnimation> read_animations(const pugi::xml_node page) {
  std::vector<ReadAnimation> result;
  const pugi::xml_node main =
      page.child("anim:par")
          .find_child_by_attribute("anim:seq", "presentation:node-type",
                                   "main-sequence");
  std::uint32_t step = 0;
  for (const pugi::xml_node group : main.children("anim:par")) {
    if (smil_seconds(group.attribute("smil:begin").value()) == std::nullopt) {
      ++step;
    }
    for (const pugi::xml_node sub_group : group.children("anim:par")) {
      const double delay =
          smil_seconds(sub_group.attribute("smil:begin").value()).value_or(0);
      for (const pugi::xml_node effect : sub_group.children("anim:par")) {
        if (std::optional<ReadAnimation> animation =
                read_animation(effect, step, delay);
            animation.has_value()) {
          result.push_back(*animation);
        }
      }
    }
  }
  return result;
}

} // namespace

std::vector<abstract::EmbeddedFont> Document::embedded_fonts() const {
  std::vector<abstract::EmbeddedFont> result;
  if (m_files == nullptr) {
    return result;
  }
  for (const pugi::xml_node root :
       {m_styles_xml.document_element(), m_content_xml.document_element()}) {
    for (const pugi::xml_node face :
         root.child("office:font-face-decls").children("style:font-face")) {
      const std::string family = util::string::trim(
          face.attribute("svg:font-family").value(),
          [](const char c) { return c == '\'' || c == '"' || c == ' '; });
      for (const pugi::xml_node uri :
           face.child("svg:font-face-src").children("svg:font-face-uri")) {
        const std::string href = uri.attribute("xlink:href").value();
        if (href.empty() || href.contains(':')) {
          continue;
        }
        const AbsPath path = Path(href).make_absolute();
        bool bold = false;
        bool italic = false;
        if (!m_files->is_file(path)) {
          continue;
        }
        abstract::EmbeddedFont font{.family = family,
                                    .name = path.string(),
                                    .file = m_files->open(path)};
        // LibreOffice states the face, other writers leave it to the file
        const pugi::xml_attribute weight = uri.attribute("loext:font-weight");
        const pugi::xml_attribute style = uri.attribute("loext:font-style");
        if (weight || style) {
          bold = std::string_view(weight.value()) == "bold";
          italic = std::string_view(style.value()) == "italic";
        } else if (const std::optional<font::sfnt::FaceName> name =
                       font::sfnt::read_face_name(
                           util::stream::read(*font.file->stream()));
                   name.has_value()) {
          bold = name->bold;
          italic = name->italic;
        }
        font.weight = bold ? FontWeight::bold : FontWeight::normal;
        font.style = italic ? FontStyle::italic : FontStyle::normal;
        if (!std::ranges::any_of(result,
                                 [&](const abstract::EmbeddedFont &other) {
                                   return other.name == font.name &&
                                          other.family == font.family &&
                                          other.weight == font.weight &&
                                          other.style == font.style;
                                 })) {
          result.push_back(std::move(font));
        }
      }
    }
  }
  return result;
}

/// `zxx` and `none` state no language. LibreOffice writes `qlt` and the whole
/// tag in `style:rfc-language-tag` where the three attributes cannot spell it.
std::optional<std::string> Document::locale() const {
  const auto stated = [](const pugi::xml_attribute attribute) {
    const std::string_view value = attribute.value();
    return !value.empty() && value != "zxx" && value != "none";
  };
  for (const char *family : {"table-cell", "paragraph", "graphic"}) {
    const pugi::xml_node properties =
        m_style_registry.default_style_node(family).child(
            "style:text-properties");
    if (const pugi::xml_attribute tag =
            properties.attribute("style:rfc-language-tag");
        stated(tag)) {
      return tag.value();
    }
    const pugi::xml_attribute language = properties.attribute("fo:language");
    if (!stated(language)) {
      continue;
    }
    std::string result = language.value();
    for (const char *subtag : {"fo:script", "fo:country"}) {
      if (const pugi::xml_attribute attribute = properties.attribute(subtag);
          stated(attribute)) {
        result += '-';
        result += attribute.value();
      }
    }
    return result;
  }
  return std::nullopt;
}

bool Document::is_savable(const bool encrypted) const noexcept {
  // a flat document is no package, which is what carries the encryption
  return encrypted ? m_files != nullptr : !is_decrypted();
}

void Document::save(std::ostream &out) const {
  if (!is_savable(false)) {
    throw UnsupportedOperation();
  }

  // no package to rebuild: a flat document is the one tree, with the
  // declaration the parse dropped
  if (m_files == nullptr) {
    out << R"(<?xml version="1.0"?>)";
    print_content_(out);
    return;
  }

  package_().save(out);
}

void Document::save(std::ostream &out, const char *password) const {
  if (!is_savable(true)) {
    throw UnsupportedOperation();
  }
  encrypt(package_(), password).save(out);
}

zip::ZipArchive Document::package_() const {
  // TODO this would decrypt/inflate and encrypt/deflate again
  zip::ZipArchive archive;

  // `mimetype` has to be the first file and uncompressed
  if (m_files->is_file(AbsPath("/mimetype"))) {
    archive.insert_file(std::end(archive), RelPath("mimetype"),
                        m_files->open(AbsPath("/mimetype")), 0);
  }

  for (auto walker = m_files->file_walker(AbsPath("/")); !walker->end();
       walker->next()) {
    const AbsPath &abs_path = walker->path();
    RelPath rel_path = abs_path.rebase(AbsPath("/"));
    if (abs_path == Path("/mimetype")) {
      continue;
    }
    if (walker->is_directory()) {
      archive.insert_directory(std::end(archive), rel_path);
      continue;
    }
    if (const auto part = m_parts.find(abs_path); part != m_parts.end()) {
      std::stringstream content;
      xml::print_document(part->second, content);
      archive.insert_file(std::end(archive), rel_path,
                          std::make_shared<MemoryFile>(content.str()));
      continue;
    }
    if (abs_path == Path("/content.xml") || abs_path == Path("/styles.xml")) {
      std::stringstream content;
      if (abs_path == Path("/content.xml")) {
        print_content_(content);
      } else {
        xml::print_document(m_styles_xml, content);
      }
      auto tmp = std::make_shared<MemoryFile>(content.str());
      archive.insert_file(std::end(archive), rel_path, tmp);
      continue;
    }
    archive.insert_file(std::end(archive), rel_path, m_files->open(abs_path));
  }
  for (const auto &[abs_path, data] : added_files_()) {
    archive.insert_file(std::end(archive), abs_path.rebase(AbsPath("/")),
                        std::make_shared<MemoryFile>(data));
  }

  return archive;
}

void Document::print_content_(std::ostream &out) const {
  if (!has_placeholders(body_content(m_content_xml.document_element()))) {
    xml::print_document(m_content_xml, out);
    return;
  }
  // a copy: the paragraph of an empty placeholder stays editable after a save
  pugi::xml_document content;
  content.reset(m_content_xml);
  settle_placeholders(body_content(content.document_element()));
  xml::print_document(content, out);
}

void Document::write_picture(pugi::xml_node frame,
                             const abstract::NewImage &image) {
  frame.append_attribute("svg:width")
      .set_value(length_string(image.width).c_str());
  frame.append_attribute("svg:height")
      .set_value(length_string(image.height).c_str());
  pugi::xml_node picture = frame.append_child("draw:image");
  if (m_files == nullptr) {
    picture.append_child("office:binary-data")
        .text()
        .set(crypto::util::base64_encode(image.data).c_str());
    return;
  }
  const AbsPath path =
      free_path_(AbsPath("/Pictures"), "odrImage",
                 image.media_type.substr(image.media_type.find('/') + 1));
  const std::string href = path.rebase(AbsPath("/")).string();
  add_file_(path, image.data);
  // a package without a manifest was not valid to begin with
  if (pugi::xml_node manifest = part(AbsPath("/META-INF/manifest.xml"))) {
    pugi::xml_node entry = manifest.append_child("manifest:file-entry");
    entry.append_attribute("manifest:full-path").set_value(href.c_str());
    entry.append_attribute("manifest:media-type")
        .set_value(image.media_type.c_str());
  }
  picture.append_attribute("xlink:href").set_value(href.c_str());
  picture.append_attribute("xlink:type").set_value("simple");
  picture.append_attribute("xlink:show").set_value("embed");
  picture.append_attribute("xlink:actuate").set_value("onLoad");
}

pugi::xml_node Document::part(const AbsPath &path) {
  if (path == Path("/styles.xml")) {
    return m_styles_xml.document_element();
  }
  if (path == Path("/content.xml")) {
    return m_content_xml.document_element();
  }
  if (m_files == nullptr || !m_files->is_file(path)) {
    return {};
  }
  if (const auto parsed = m_parts.find(path); parsed != m_parts.end()) {
    return parsed->second.document_element();
  }
  pugi::xml_document document = path == Path("/META-INF/manifest.xml")
                                    ? read_manifest(*m_files->open(path))
                                    : parse_xml(*m_files, path);
  return m_parts.emplace(path, std::move(document))
      .first->second.document_element();
}

namespace {

/// Absent or unparsable geometry yields nullopt rather than throwing.
std::optional<Measure> read_measure(const pugi::xml_attribute attribute) {
  if (!attribute) {
    return std::nullopt;
  }
  try {
    return Measure(attribute.value());
  } catch (...) { // NOLINT(bugprone-empty-catch)
    return std::nullopt;
  }
}

/// Same, for attributes the API reports unconditionally.
Measure read_measure_or_zero(const pugi::xml_attribute attribute) {
  return read_measure(attribute).value_or(Measure(0, DynamicUnit()));
}

/// The unit an `svg:d` with no view box is written in (19.180).
Measure hundredth_millimetres(const double value) {
  return Measure(value / 100.0, DynamicUnit("mm"));
}

/// A `draw:connector` states no box of its own, so its path is what places it.
std::optional<DrawingPath> connector_box(const pugi::xml_node node) {
  if (std::strcmp(node.name(), "draw:connector") != 0) {
    return {};
  }
  return read_path(node);
}

/// Every attribute a cell states its value with, so a cell left with its
/// formula alone states no result. [ODF 1.2] 19.385 and around it.
void remove_value_attributes(pugi::xml_node node) {
  static constexpr std::array stated = {
      "office:value-type", "office:value",      "office:boolean-value",
      "office:date-value", "office:time-value", "office:string-value",
      "office:currency",   "calcext:value-type"};
  for (const char *attribute : stated) {
    node.remove_attribute(attribute);
  }
}

bool states_text(const pugi::xml_node node) {
  return std::ranges::any_of(node.children(), [](const pugi::xml_node child) {
    if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata) {
      return *child.value() != '\0';
    }
    const std::string_view name = child.name();
    if (name == "text:s" || name == "text:tab") {
      return true;
    }
    return name != "office:annotation" && !name.starts_with("draw:") &&
           states_text(child);
  });
}

bool states_value(const pugi::xml_node cell) {
  return !cell.attribute("office:value").empty() ||
         !cell.attribute("office:date-value").empty() ||
         !cell.attribute("office:time-value").empty() ||
         !cell.attribute("office:boolean-value").empty();
}

/// [ODF 1.2] 4.3.2.1 `meta:generator`, from the flat document or `meta.xml`.
std::string read_generator(const pugi::xml_node content_root,
                           const abstract::ReadableFilesystem *files) {
  if (const pugi::xml_node meta = content_root.child("office:meta")) {
    return meta.child("meta:generator").text().get();
  }
  if (files == nullptr || !files->is_file(AbsPath("/meta.xml"))) {
    return {};
  }
  try {
    const pugi::xml_document meta_xml =
        xml::parse(*files, AbsPath("/meta.xml"));
    return meta_xml.document_element()
        .child("office:meta")
        .child("meta:generator")
        .text()
        .get();
  } catch (const std::exception &) {
    // a malformed `meta.xml` names no generator
    return {};
  }
}

/// As LibreOffice's `GradientStyle.cxx` reads it; see AGENTS.md.
bool gradient_angles_in_tenths(const std::string_view office_version,
                               const std::string_view generator) {
  const std::optional<double> version = util::number::parse(office_version);
  if (!version.has_value() || *version < 1.2) {
    return true;
  }
  if (*version > 1.2) {
    return false;
  }
  for (const std::string_view name :
       {"OpenOffice.org", "StarOffice", "Apache_OpenOffice", "OpenOffice/"}) {
    if (generator.starts_with(name)) {
      return true;
    }
  }
  if (!generator.contains("LibreOffice_project/")) {
    return false;
  }
  const std::size_t slash = generator.find('/');
  std::uint32_t major = 0;
  return std::from_chars(generator.data() + slash + 1,
                         generator.data() + generator.size(), major)
                 .ec == std::errc{} &&
         major < 7;
}

/// Boolean `&` uses words from LibreOffice 27.2 (commit 5663da9fa7).
/// Unknown for other generators or 27.2 alpha builds.
std::optional<bool> boolean_word_of(std::string_view generator) {
  for (const std::string_view name : {"LibreOffice/", "LibreOfficeDev/"}) {
    if (!generator.starts_with(name)) {
      continue;
    }
    generator.remove_prefix(name.size());
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    const auto [dot, major_error] = std::from_chars(
        generator.data(), generator.data() + generator.size(), major);
    if (major_error != std::errc{} ||
        dot == generator.data() + generator.size() || *dot != '.' ||
        std::from_chars(dot + 1, generator.data() + generator.size(), minor)
                .ec != std::errc{}) {
      return std::nullopt;
    }
    if (major < 27 || (major == 27 && minor < 2)) {
      return false;
    }
    const std::string_view version = generator.substr(0, generator.find('$'));
    if (major == 27 && minor == 2 && version.contains("alpha")) {
      return std::nullopt;
    }
    return true;
  }
  return std::nullopt;
}

/// [ODF 1.2] 19.385 `office:value-type`. A cell stating neither a type nor
/// any content is empty, which a cell holding an empty text is not.
ValueType value_type_of(const pugi::xml_node node) {
  // LibreOffice states an error a formula computed as a text of its spelling
  if (std::strcmp("error", node.attribute("calcext:value-type").value()) == 0) {
    return ValueType::error;
  }
  const char *value_type = node.attribute("office:value-type").value();
  // a percentage and a currency state their number in `office:value` too
  if (std::strcmp("float", value_type) == 0 ||
      std::strcmp("percentage", value_type) == 0 ||
      std::strcmp("currency", value_type) == 0) {
    return ValueType::float_number;
  }
  if (std::strcmp("boolean", value_type) == 0) {
    return ValueType::boolean;
  }
  if (std::strcmp("date", value_type) == 0) {
    return ValueType::date;
  }
  if (std::strcmp("time", value_type) == 0) {
    return ValueType::time;
  }
  // a comment and a drawing hang on the cell and are no value of it
  if (*value_type == '\0' &&
      std::ranges::none_of(node.children(), [](const pugi::xml_node child) {
        const std::string_view name = child.name();
        return child.type() == pugi::node_element &&
               name != "office:annotation" && !name.starts_with("draw:");
      })) {
    return ValueType::unknown;
  }
  return ValueType::string;
}

/// An `office:date-value`, `YYYY-MM-DD` with an optional `THH:MM:SS` and a
/// fraction of a second, as days since 1899-12-30. Nothing where it is none.
std::optional<double> date_days(const std::string_view text) {
  if (text.size() < 10 || text[4] != '-' || text[7] != '-') {
    return std::nullopt;
  }
  const auto year =
      util::number::parse_integer<std::int64_t>(text.substr(0, 4));
  const auto month =
      util::number::parse_integer<std::uint32_t>(text.substr(5, 2));
  const auto day =
      util::number::parse_integer<std::uint32_t>(text.substr(8, 2));
  if (!year.has_value() || !month.has_value() || !day.has_value() ||
      *month < 1 || *month > 12 || *day < 1 || *day > 31) {
    return std::nullopt;
  }
  const double result =
      static_cast<double>(number_format::days_from_civil(*year, *month, *day));
  if (text.size() == 10) {
    return result;
  }
  if (text.size() < 19 || text[10] != 'T' || text[13] != ':' ||
      text[16] != ':') {
    return std::nullopt;
  }
  const auto hours =
      util::number::parse_integer<std::uint32_t>(text.substr(11, 2));
  const auto minutes =
      util::number::parse_integer<std::uint32_t>(text.substr(14, 2));
  std::string_view seconds = text.substr(17);
  if (seconds.ends_with('Z')) {
    seconds.remove_suffix(1);
  }
  const std::optional<double> second = util::number::parse(seconds);
  if (!hours.has_value() || !minutes.has_value() || !second.has_value()) {
    return std::nullopt;
  }
  return result + (*hours * 3600.0 + *minutes * 60.0 + *second) / 86400;
}

/// An `office:time-value`, an ISO 8601 duration such as `PT18H30M00S`, as
/// days. Nothing where it is none.
std::optional<double> duration_days(std::string_view text) {
  const bool negative = text.starts_with('-');
  if (negative) {
    text.remove_prefix(1);
  }
  if (!text.starts_with('P')) {
    return std::nullopt;
  }
  text.remove_prefix(1);
  double result = 0;
  bool time = false;
  while (!text.empty()) {
    if (text.front() == 'T') {
      time = true;
      text.remove_prefix(1);
      continue;
    }
    const std::size_t unit = text.find_first_of("DHMS");
    const std::optional<double> amount =
        unit == std::string_view::npos
            ? std::nullopt
            : util::number::parse(text.substr(0, unit));
    if (!amount.has_value()) {
      return std::nullopt;
    }
    switch (text[unit]) {
    case 'D':
      result += *amount;
      break;
    case 'H':
      result += *amount / 24;
      break;
    case 'M':
      // a month before `T` has no length in days
      if (!time) {
        return std::nullopt;
      }
      result += *amount / 1440;
      break;
    default:
      result += *amount / 86400;
      break;
    }
    text.remove_prefix(unit + 1);
  }
  return negative ? -result : result;
}

/// Seconds with nanosecond precision, omitting a zero fractional part.
std::string seconds_value(const std::int64_t nanoseconds) {
  std::string result = fmt::format("{:02d}", nanoseconds / 1000000000);
  if (const std::int64_t fraction = nanoseconds % 1000000000; fraction != 0) {
    std::string digits = fmt::format("{:09d}", fraction);
    digits.erase(digits.find_last_not_of('0') + 1);
    result += "." + digits;
  }
  return result;
}

/// @p days since 1899-12-30 as an `office:date-value`.
std::string date_value(const double days) {
  constexpr std::int64_t ticks_per_second = 1000000000;
  constexpr std::int64_t ticks_per_day = 86400 * ticks_per_second;
  std::int64_t day = static_cast<std::int64_t>(std::floor(days));
  const std::int64_t ticks = std::llround((days - static_cast<double>(day)) *
                                          static_cast<double>(ticks_per_day));
  day += ticks / ticks_per_day;
  const std::int64_t time = ticks % ticks_per_day;
  const std::int64_t seconds = time / ticks_per_second;
  const auto [year, month, month_day] = number_format::civil_from_days(day);
  std::string result =
      fmt::format("{:04d}-{:02d}-{:02d}", year, month, month_day);
  if (time != 0) {
    result +=
        fmt::format("T{:02d}:{:02d}:{}", seconds / 3600, seconds / 60 % 60,
                    seconds_value(time % (60 * ticks_per_second)));
  }
  return result;
}

/// @p days as an `office:time-value`, preserving fractional seconds.
std::string time_value(const double days) {
  constexpr std::int64_t ticks_per_second = 1000000000;
  const double magnitude = std::abs(days);
  const auto hours = static_cast<std::int64_t>(std::floor(magnitude)) * 24;
  const std::int64_t ticks =
      std::llround(std::fmod(magnitude, 1) * 86400 * ticks_per_second);
  const std::int64_t seconds = ticks / ticks_per_second;
  return fmt::format("{}PT{:02d}H{:02d}M{}S", days < 0 ? "-" : "",
                     hours + seconds / 3600, seconds / 60 % 60,
                     seconds_value(ticks % (60 * ticks_per_second)));
}

/// Whether the engine has a form to write @p value in.
bool writable(const CellValue &value) {
  switch (value.type()) {
  case ValueType::unknown:
  case ValueType::string:
  case ValueType::float_number:
  case ValueType::boolean:
    return true;
  case ValueType::date:
    // the years an `office:date-value` spells in four digits
    return value.has_number() &&
           value.number() >= number_format::days_from_civil(1, 1, 1) &&
           value.number() < number_format::days_from_civil(10000, 1, 1);
  case ValueType::time:
    return value.has_number() &&
           std::abs(value.number()) <
               static_cast<double>(std::numeric_limits<std::int64_t>::max()) /
                   86400;
  case ValueType::error:
    return false;
  }
  return false;
}

using TreeEditor = xml::TreeEditor<ElementRegistry>;
using xml::NodeSpan;

/// Writes @p text as odf text nodes before @p before, or at the end of
/// @p parent where that is null. Empty text still gets a node to anchor to.
NodeSpan write_text_nodes(pugi::xml_node parent, const pugi::xml_node before,
                          const std::string &text) {
  NodeSpan span;

  const auto track = [&](const pugi::xml_node new_node) {
    if (!span.first) {
      span.first = new_node;
    }
    span.last = new_node;
    return new_node;
  };
  const auto insert = [&](const pugi::xml_node_type type) {
    return track(before ? parent.insert_child_before(type, before)
                        : parent.append_child(type));
  };
  const auto insert_named = [&](const char *name) {
    return track(before ? parent.insert_child_before(name, before)
                        : parent.append_child(name));
  };
  const auto insert_spaces = [&](const std::size_t count) {
    insert_named("text:s").append_attribute("text:c").set_value(count);
  };

  for (const xml::StringToken &token : xml::tokenize_text(text)) {
    switch (token.type) {
    case xml::StringToken::Type::none:
      break;
    case xml::StringToken::Type::string: {
      // [ODF 1.2] 6.1.2: a space beside a tab, a break or the end of a
      // paragraph is white space a reader may drop
      const std::string_view string = token.string;
      const bool leading = string.starts_with(' ');
      const bool trailing = string.size() > 1 && string.ends_with(' ');
      if (leading) {
        insert_spaces(1);
      }
      if (const std::string_view inner =
              string.substr(leading, string.size() - leading - trailing);
          !inner.empty()) {
        insert(pugi::xml_node_type::node_pcdata)
            .text()
            .set(std::string(inner).c_str());
      }
      if (trailing) {
        insert_spaces(1);
      }
    } break;
    case xml::StringToken::Type::spaces:
      insert_spaces(token.string.size());
      break;
    case xml::StringToken::Type::tabs: {
      for (std::size_t i = 0; i < token.string.size(); ++i) {
        insert_named("text:tab");
      }
    } break;
    }
  }

  if (!span.first) {
    insert(pugi::xml_node_type::node_pcdata);
  }
  return span;
}

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::TextRootView, abstract::SlideView,
    abstract::PageView, abstract::SheetView, abstract::SheetCellView,
    abstract::MasterPageView, abstract::LineBreakView, abstract::ParagraphView,
    abstract::SpanView, abstract::TextView, abstract::LinkView,
    abstract::BookmarkView, abstract::AnnotationView, abstract::ListView,
    abstract::ListItemView, abstract::TableView, abstract::TableColumnView,
    abstract::TableRowView, abstract::TableCellView, abstract::FrameView,
    abstract::ImageView, abstract::SheetEditor, abstract::ParagraphEditor,
    abstract::TextEditor, abstract::TableEditor, abstract::FrameEditor>;

/// `style:repeat` ([OpenDocument] 20.341); `repeat` where it is missing.
BitmapRepeat read_bitmap_repeat(const pugi::xml_attribute attribute) {
  const std::string_view value = attribute.value();
  if (value == "stretch") {
    return BitmapRepeat::stretch;
  }
  if (value == "no-repeat") {
    return BitmapRepeat::no_repeat;
  }
  return BitmapRepeat::repeat;
}

/// The paper of a layout stating no size: A4 portrait.
constexpr double default_paper_width_cm = 21;
constexpr double default_paper_height_cm = 29.7;

/// @p layout with the default paper's width and height where it states none.
PageLayout with_default_paper(PageLayout layout) {
  if (!layout.width.has_value()) {
    layout.width = Measure(default_paper_width_cm, DynamicUnit("cm"));
  }
  if (!layout.height.has_value()) {
    layout.height = Measure(default_paper_height_cm, DynamicUnit("cm"));
  }
  return layout;
}

class ElementAdapter final : public AdapterBase,
                             public abstract::SpreadsheetView,
                             public abstract::PresentationView,
                             public abstract::DrawingView,
                             public abstract::SpreadsheetEditor,
                             public abstract::PresentationEditor,
                             public abstract::DrawingEditor {
public:
  ElementAdapter(Document &document, ElementRegistry &registry)
      : AdapterBase(registry), m_document(&document), m_edits(&document) {}

  [[nodiscard]] SheetEdits &spreadsheet_edits() override { return m_edits; }
  [[nodiscard]] formula::Settings
  spreadsheet_formula_settings() const override {
    return m_document->formula_settings();
  }
  [[nodiscard]] std::vector<formula::Name>
  spreadsheet_formula_names() const override {
    return m_document->formula_names();
  }
  /// An `.ods` holds the copies as sheets of their own.
  [[nodiscard]] std::vector<formula::ExternalSheet>
  spreadsheet_external_sheets() const override {
    return {};
  }

  [[nodiscard]] bool
  element_is_editable(const ElementIdentifier element_id) const override {
    const ElementRegistry::Element &element =
        m_registry->element_at(element_id);
    if (element.type == ElementType::sheet_cell) {
      return !m_registry->sheet_cell_element_at(element_id).is_repeated;
    }
    // a field's text is computed, and LibreOffice computes it again; a
    // ruby's base cannot be split, and its annotation is not shown
    if (element.type == ElementType::group &&
        (is_text_field(element.node.name()) ||
         std::strcmp(element.node.name(), "text:ruby") == 0)) {
      return false;
    }
    if (element.parent_id != null_element_id) {
      return element_is_editable(element.parent_id);
    }
    return true;
  }

  [[nodiscard]] PageLayout
  text_root_page_layout(const ElementIdentifier element_id) const override {
    if (const ElementIdentifier master_page_id =
            text_root_first_master_page(element_id);
        master_page_id != null_element_id) {
      return with_default_paper(master_page_page_layout(master_page_id));
    }
    return {};
  }
  [[nodiscard]] ElementIdentifier text_root_first_master_page(
      const ElementIdentifier element_id) const override {
    // page one is the first content's, as in LibreOffice
    for (ElementIdentifier child = element_first_child(element_id);
         child != null_element_id; child = element_next_sibling(child)) {
      if (is_page_anchored(Element(this, child))) {
        continue;
      }
      if (const ElementIdentifier master_page_id =
              element_type(child) == ElementType::paragraph
                  ? paragraph_master_page(child)
                  : null_element_id;
          master_page_id != null_element_id) {
        return master_page_id;
      }
      break;
    }
    const StyleRegistry &styles = m_document->style_registry();
    if (const ElementIdentifier standard = styles.master_page("Standard");
        standard != null_element_id) {
      return standard;
    }
    return styles.first_master_page();
  }

  [[nodiscard]] PageLayout
  slide_page_layout(const ElementIdentifier element_id) const override {
    if (const ElementIdentifier master_page_id = slide_master_page(element_id);
        master_page_id != null_element_id) {
      return master_page_page_layout(master_page_id);
    }
    return {};
  }
  [[nodiscard]] ElementIdentifier
  slide_master_page(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute master_page_name_attr =
            node.attribute("draw:master-page-name");
        master_page_name_attr) {
      return m_document->style_registry().master_page(
          master_page_name_attr.value());
    }
    return {};
  }
  [[nodiscard]] std::string
  slide_name(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return node.attribute("draw:name").value();
  }
  [[nodiscard]] GraphicStyle
  slide_background(const ElementIdentifier element_id) const override {
    return page_like_background(element_id, slide_master_page(element_id));
  }
  [[nodiscard]] std::optional<SlideTransition>
  slide_transition(const ElementIdentifier element_id) const override {
    const pugi::xml_node page = get_node(element_id);
    return read_transition(m_document->style_registry().drawing_page_properties(
                               page.attribute("draw:style-name").value()),
                           page.child("anim:par")
                               .child("anim:par")
                               .child("anim:transitionFilter"));
  }
  [[nodiscard]] std::vector<SlideAnimation>
  slide_animations(const ElementIdentifier element_id) const override {
    std::vector<SlideAnimation> result;
    const pugi::xml_node page = get_node(element_id);
    for (const ReadAnimation &animation : read_animations(page)) {
      const pugi::xml_node node =
          page.find_node([&animation](const pugi::xml_node candidate) {
            return animation.target == candidate.attribute("xml:id").value() ||
                   animation.target == candidate.attribute("draw:id").value();
          });
      const bool paragraph = std::string_view(node.name()) == "text:p" ||
                             std::string_view(node.name()) == "text:h";
      const ElementIdentifier target =
          node ? find_element_(element_id, node,
                               paragraph ? ElementType::paragraph
                                         : ElementType::frame)
               : null_element_id;
      if (target != null_element_id) {
        SlideAnimation entry(Element(this, target), animation.step,
                             animation.kind, animation.effect,
                             animation.duration);
        entry = entry.with_delay(animation.delay);
        if (animation.direction.has_value()) {
          entry = entry.with_direction(*animation.direction);
        }
        result.push_back(entry);
      }
    }
    return result;
  }
  [[nodiscard]] bool
  slide_hidden(const ElementIdentifier element_id) const override {
    return std::string_view(
               m_document->style_registry()
                   .drawing_page_properties(get_node(element_id)
                                                .attribute("draw:style-name")
                                                .value())
                   .attribute("presentation:visibility")
                   .value()) == "hidden";
  }

  [[nodiscard]] PageLayout
  page_layout(const ElementIdentifier element_id) const override {
    if (const ElementIdentifier master_page_id = page_master_page(element_id);
        master_page_id != null_element_id) {
      return with_default_paper(master_page_page_layout(master_page_id));
    }
    return with_default_paper({});
  }
  [[nodiscard]] ElementIdentifier
  page_master_page(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute master_page_name_attr =
            node.attribute("draw:master-page-name");
        master_page_name_attr) {
      return m_document->style_registry().master_page(
          master_page_name_attr.value());
    }
    return {};
  }
  [[nodiscard]] std::string
  page_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("draw:name").value();
  }
  [[nodiscard]] GraphicStyle
  page_background(const ElementIdentifier element_id) const override {
    return page_like_background(element_id, page_master_page(element_id));
  }

  [[nodiscard]] std::string
  sheet_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("table:name").value();
  }
  [[nodiscard]] PageLayout
  sheet_page_layout(const ElementIdentifier element_id) const override {
    // The table style names the master page (20.383); a sheet that names none
    // takes the first.
    ElementIdentifier master_page_id =
        m_document->style_registry().master_page_of_style(
            get_node(element_id).attribute("table:style-name").value());
    if (master_page_id == null_element_id) {
      master_page_id = m_document->style_registry().first_master_page();
    }
    if (master_page_id == null_element_id) {
      return {};
    }
    return master_page_page_layout(master_page_id);
  }
  [[nodiscard]] TableDimensions
  sheet_dimensions(const ElementIdentifier element_id) const override {
    return m_registry->sheet_element_at(element_id).dimensions;
  }
  [[nodiscard]] TableDimensions
  sheet_content(const ElementIdentifier element_id,
                const std::optional<TableDimensions> range) const override {
    const TableDimensions limit = range.value_or(
        TableDimensions(std::numeric_limits<std::uint32_t>::max(),
                        std::numeric_limits<std::uint32_t>::max()));
    TableDimensions result;
    for_each_cell_run(element_id, [&](const ElementRegistry::Sheet::Cell &cell,
                                      const std::uint32_t row,
                                      const TableDimensions &repeated) {
      if ((!cell.node.first_child() && !states_value(cell.node)) ||
          row >= limit.rows || cell.begin >= limit.columns) {
        return;
      }
      const std::uint32_t colspan = std::max(
          1u, cell.node.attribute("table:number-columns-spanned").as_uint(1));
      const std::uint32_t rowspan = std::max(
          1u, cell.node.attribute("table:number-rows-spanned").as_uint(1));
      const auto end_row = static_cast<std::uint32_t>(std::min<std::uint64_t>(
          std::uint64_t{row} + repeated.rows + rowspan - 1, limit.rows));
      const auto end_column =
          static_cast<std::uint32_t>(std::min<std::uint64_t>(
              std::uint64_t{cell.end} + colspan - 1, limit.columns));
      result.rows = std::max(result.rows, end_row);
      result.columns = std::max(result.columns, end_column);
    });

    return result;
  }
  [[nodiscard]] ElementIdentifier
  sheet_cell(const ElementIdentifier element_id, const std::uint32_t column,
             const std::uint32_t row) const override {
    return m_registry->sheet_cell_id(element_id, column, row);
  }
  [[nodiscard]] ElementIdentifier
  sheet_first_shape(const ElementIdentifier element_id) const override {
    return m_registry->sheet_element_at(element_id).first_shape_id;
  }
  /// The runs the parser indexed, not the grid they stand for: a repeat is
  /// one entry however many positions it covers.
  void sheet_visit_formulas(
      const ElementIdentifier element_id,
      const abstract::SheetFormulaVisitor &visitor) const override {
    for_each_cell_run(element_id, [&](const ElementRegistry::Sheet::Cell &cell,
                                      const std::uint32_t row,
                                      const TableDimensions &repeated) {
      if (const pugi::xml_attribute formula =
              cell.node.attribute("table:formula")) {
        // [ODF 1.2] 19.684: an array formula states the range it fills
        const pugi::xml_attribute matrix_columns =
            cell.node.attribute("table:number-matrix-columns-spanned");
        const TableDimensions span =
            matrix_columns
                ? TableDimensions(
                      cell.node.attribute("table:number-matrix-rows-spanned")
                          .as_uint(1),
                      matrix_columns.as_uint(1))
                : repeated;
        visitor(cell.begin, row, span, bool(matrix_columns), formula.value());
      }
    });
  }
  bool
  sheet_visit_cells(const ElementIdentifier element_id,
                    const abstract::SheetCellVisitor &visitor) const override {
    for_each_cell_run(element_id, [&](const ElementRegistry::Sheet::Cell &cell,
                                      const std::uint32_t row,
                                      const TableDimensions &repeated) {
      if (cell.element_id != null_element_id) {
        visitor(cell.begin, row, repeated, cell.element_id);
      }
    });
    return true;
  }
  /// Calls @p visit with every cell run of the sheet the parser indexed, the
  /// row it starts at, and the rows and columns its repeat stands for.
  template <typename Visit>
  void for_each_cell_run(const ElementIdentifier element_id,
                         const Visit &visit) const {
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(element_id);
    std::uint32_t row = 0;
    for (const ElementRegistry::Sheet::Row &run : sheet.rows) {
      for (const ElementRegistry::Sheet::Cell &cell : sheet.row_cells(run)) {
        visit(cell, row, TableDimensions(run.end - row, cell.end - cell.begin));
      }
      row = run.end;
    }
  }
  /// [ODF 1.2] 19.385: the value is an attribute and the `text:p` under the
  /// cell shows it, so both are written or the file contradicts itself.
  void sheet_set_cell(const ElementIdentifier element_id,
                      const std::uint32_t column, const std::uint32_t row,
                      const CellValue &value) override {
    if (!writable(value)) {
      throw UnsupportedOperation();
    }
    if (is_covered(element_id, column, row)) {
      throw UnsupportedOperation();
    }
    // a formula a reader cannot parse would be one LibreOffice cannot either
    if (value.has_formula() &&
        !formula::parse(value.formula(), formula::Syntax::opendocument)
             .has_value()) {
      throw UnsupportedOperation();
    }
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);

    ElementIdentifier cell_id = null_element_id;
    if (cell == nullptr) {
      // the sheet stops before the position, so there is nothing to refuse
      cell_id = grow_to_cell(element_id, column, row);
    } else {
      cell_id = cell->element_id;

      // both refusals are decided before the split writes anything
      if (cell->node.attribute("table:number-matrix-columns-spanned")) {
        throw UnsupportedOperation(); // the anchor of an array formula
      }
      if (cell_id != null_element_id && !holds_plain_lines(cell_id)) {
        throw UnsupportedOperation();
      }

      if (cell_id == null_element_id ||
          m_registry->sheet_cell_element_at(cell_id).is_repeated) {
        cell_id = claim_cell(element_id, column, row); // `cell` is stale after
      }
    }

    pugi::xml_node node = get_node(cell_id);
    const bool had_formula = !node.attribute("table:formula").empty();
    const std::string text =
        shown_value(element_id, cell_id, {column, row}, value)
            .value_or(value.has_text() ? value.text() : "");
    write_lines(cell_id, text);

    remove_value_attributes(node);
    node.remove_attribute("table:formula");
    if (value.has_formula()) {
      node.append_attribute("table:formula")
          .set_value(
              ("of:=" + std::string(formula::strip_prefix(value.formula())))
                  .c_str());
    }

    switch (value.type()) {
    case ValueType::unknown:
      break;
    case ValueType::string:
      node.append_attribute("office:value-type").set_value("string");
      break;
    case ValueType::float_number:
      node.append_attribute("office:value-type").set_value("float");
      node.append_attribute("office:value")
          .set_value(fmt::format("{}", value.number()).c_str());
      break;
    case ValueType::boolean:
      node.append_attribute("office:value-type").set_value("boolean");
      node.append_attribute("office:boolean-value")
          .set_value(value.has_number() && value.number() != 0 ? "true"
                                                               : "false");
      break;
    case ValueType::date:
      node.append_attribute("office:value-type").set_value("date");
      node.append_attribute("office:date-value")
          .set_value(date_value(value.number()).c_str());
      break;
    case ValueType::time:
      node.append_attribute("office:value-type").set_value("time");
      node.append_attribute("office:time-value")
          .set_value(time_value(value.number()).c_str());
      break;
    case ValueType::error:
      throw UnsupportedOperation(); // `writable` refused it above
    }

    // an empty `text:p` is an empty text, not nothing
    if (value.type() == ValueType::unknown && !value.has_text()) {
      drop_cell_result(
          *m_registry->sheet_element_at(element_id).cell(column, row));
    }
    drop_stale_results(element_id, column, row);
    m_edits.note_written(element_id, TablePosition(column, row));
    if (had_formula || value.has_formula()) {
      m_edits.note_formula_changed();
    }
  }

  /// [ODF 1.2] 19.385: caches results as value attributes and `text:p`, using
  /// the data style for the type and `calcext:value-type` for errors.
  void sheet_set_result(const ElementIdentifier element_id,
                        const std::uint32_t column, const std::uint32_t row,
                        const CellValue &result) override {
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);
    if (cell == nullptr || cell->element_id == null_element_id ||
        !cell->node.attribute("table:formula") ||
        m_registry->sheet_cell_element_at(cell->element_id).is_repeated) {
      throw UnsupportedOperation();
    }
    write_result(element_id, *cell, column, row, result);
  }

  void sheet_set_array_result(const ElementIdentifier element_id,
                              const std::uint32_t column,
                              const std::uint32_t row,
                              const CellValue &result) override {
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);
    if (cell == nullptr || cell->element_id == null_element_id ||
        cell->node.attribute("table:formula") ||
        m_registry->sheet_cell_element_at(cell->element_id).is_repeated) {
      throw UnsupportedOperation();
    }
    write_result(element_id, *cell, column, row, result);
  }

  /// [ODF 1.2] 19.386 `office:value`: what a formula computes for @p cell,
  /// and its text in the cell's format. An unknown result drops the stale
  /// one.
  void write_result(const ElementIdentifier element_id,
                    const ElementRegistry::Sheet::Cell &cell,
                    const std::uint32_t column, const std::uint32_t row,
                    const CellValue &result) {
    if (result.type() == ValueType::unknown) {
      drop_cell_result(cell);
      return;
    }
    const ElementIdentifier cell_id = cell.element_id;
    const TablePosition position(column, row);

    CellValue typed = result;
    if (result.type() == ValueType::float_number) {
      switch (data_category(element_id, cell_id, position)
                  .value_or(number_format::Category::number)) {
      case number_format::Category::date:
        typed = CellValue(ValueType::date)
                    .with_number(
                        m_document->formula_settings().days(result.number()));
        break;
      case number_format::Category::time:
        typed = CellValue(ValueType::time).with_number(result.number());
        break;
      case number_format::Category::number:
        break;
      }
    }

    if ((typed.type() == ValueType::date || typed.type() == ValueType::time) &&
        !writable(typed)) {
      typed = result;
    }
    std::string text;
    if (const std::optional<std::string> shown =
            shown_value(element_id, cell_id, position, typed);
        shown.has_value()) {
      text = *shown;
    } else if (typed.type() == ValueType::boolean) {
      text = typed.number() != 0 ? "TRUE" : "FALSE";
    } else if (typed.has_number()) {
      text = number_format::Format().format(
          typed.number(), number_format::Epoch::from_1900,
          number_format::symbols_of(m_document->locale().value_or("")));
    } else if (typed.has_text()) {
      text = typed.text();
    }
    write_lines(cell_id, text);

    pugi::xml_node node = get_node(cell_id);
    remove_value_attributes(node);
    const auto type = [&](const char *value_type) {
      node.append_attribute("office:value-type").set_value(value_type);
    };
    switch (typed.type()) {
    case ValueType::unknown:
      break;
    case ValueType::string:
      type("string");
      node.append_attribute("office:string-value").set_value(text.c_str());
      break;
    case ValueType::float_number:
      type("float");
      node.append_attribute("office:value")
          .set_value(fmt::format("{}", typed.number()).c_str());
      break;
    case ValueType::boolean:
      type("boolean");
      node.append_attribute("office:boolean-value")
          .set_value(typed.number() != 0 ? "true" : "false");
      break;
    case ValueType::date:
      type("date");
      node.append_attribute("office:date-value")
          .set_value(date_value(typed.number()).c_str());
      break;
    case ValueType::time:
      type("time");
      node.append_attribute("office:time-value")
          .set_value(time_value(typed.number()).c_str());
      break;
    case ValueType::error: {
      node.append_attribute("office:value-type").set_value("string");
      node.append_attribute("office:string-value").set_value("");
      // an older file declares no `calcext`, which the attribute needs
      pugi::xml_node root = node;
      while (root.parent().type() == pugi::node_element) {
        root = root.parent();
      }
      if (!root.attribute("xmlns:calcext")) {
        root.append_attribute("xmlns:calcext")
            .set_value("urn:org:documentfoundation:names:experimental:calc:"
                       "xmlns:calcext:1.0");
      }
      node.append_attribute("calcext:value-type").set_value("error");
    } break;
    }
  }

  void sheet_set_cell_style(const ElementIdentifier element_id,
                            const std::uint32_t column, const std::uint32_t row,
                            const TableCellStyle &cell_style,
                            const TextStyle &text_style) override {
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);

    if (is_covered(element_id, column, row)) {
      throw UnsupportedOperation();
    }

    ElementIdentifier cell_id = null_element_id;
    if (cell == nullptr) {
      cell_id = grow_to_cell(element_id, column, row);
    } else {
      cell_id = cell->element_id;
      if (cell_id == null_element_id ||
          m_registry->sheet_cell_element_at(cell_id).is_repeated) {
        cell_id = claim_cell(element_id, column, row); // `cell` is stale after
      }
    }

    pugi::xml_node node = get_node(cell_id);
    const std::string name = m_document->style_registry().create_cell_style(
        automatic_styles_of(node),
        cell_style_name(element_id, cell_id, {column, row}), cell_style,
        text_style);
    pugi::xml_attribute attribute = node.attribute("table:style-name");
    if (!attribute) {
      attribute = node.prepend_attribute("table:style-name");
    }
    attribute.set_value(name.c_str());
  }

  /// LibreOffice applies a row's `table:default-cell-style-name` to the whole
  /// sheet, so a row style goes onto its cells, to the last declared column.
  void sheet_set_row_style(const ElementIdentifier element_id,
                           const std::uint32_t row,
                           const TableCellStyle &cell_style,
                           const TextStyle &text_style) override {
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(element_id);
    const pugi::xml_node row_node = claim_row(element_id, row);

    std::uint32_t stated = 0;
    for (const pugi::xml_node cell : row_node.children()) {
      stated += cell.attribute("table:number-columns-repeated").as_uint(1);
    }
    if (stated < sheet.dimensions.columns) {
      append_empty_cells(row_node, sheet.dimensions.columns - stated);
    }

    // a cell stating no style shows the row's default before its column's
    const char *row_default =
        row_node.attribute("table:default-cell-style-name").value();
    std::uint32_t column = 0;
    for (pugi::xml_node cell = row_node.first_child(); cell;) {
      const pugi::xml_node next = cell.next_sibling();
      const std::uint32_t repeated =
          cell.attribute("table:number-columns-repeated").as_uint(1);
      if (std::strcmp(cell.name(), "table:table-cell") == 0) {
        if (const pugi::xml_attribute own = cell.attribute("table:style-name");
            own || *row_default != '\0') {
          restyle(cell, "table:style-name", own ? own.value() : row_default,
                  cell_style, text_style);
        } else {
          restyle_by_column(sheet, cell, column, repeated, cell_style,
                            text_style);
        }
      }
      column += repeated;
      cell = next;
    }

    reindex_sheet(*m_registry, element_id);
  }

  /// The column's `table:default-cell-style-name`, and every cell of it that
  /// would not take that: one stating its own style, or in a row stating a
  /// default. A repeated row is not cut, because its cell stands for all.
  void sheet_set_column_style(const ElementIdentifier element_id,
                              const std::uint32_t column,
                              const TableCellStyle &cell_style,
                              const TextStyle &text_style) override {
    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(element_id);
    const pugi::xml_node sheet_node = get_node(element_id);
    grow_columns(sheet_node, sheet, column);

    const ElementRegistry::Sheet::Column *entry = sheet.column(column);
    const std::size_t index = entry - sheet.columns.data();
    split_run(entry->node, "table:number-columns-repeated",
              index == 0 ? 0 : sheet.columns[index - 1].end, entry->end,
              column);
    const pugi::xml_node column_node = entry->node;

    for_each_table_row(sheet_node, [&](const pugi::xml_node row_node) {
      std::uint32_t begin = 0;
      for (const pugi::xml_node cell : row_node.children()) {
        const std::uint32_t end =
            begin + cell.attribute("table:number-columns-repeated").as_uint(1);
        if (column >= end) {
          begin = end;
          continue;
        }
        const char *base = cell.attribute("table:style-name").value();
        if (*base == '\0') {
          base = row_node.attribute("table:default-cell-style-name").value();
        }
        if (std::strcmp(cell.name(), "table:table-cell") == 0 &&
            *base != '\0') {
          split_run(cell, "table:number-columns-repeated", begin, end, column);
          restyle(cell, "table:style-name", base, cell_style, text_style);
        }
        break;
      }
    });

    restyle(column_node, "table:default-cell-style-name",
            column_node.attribute("table:default-cell-style-name").value(),
            cell_style, text_style);
    reindex_sheet(*m_registry, element_id);
  }

  /// A row, a cell or a column declaration, and the positions it stands for.
  struct Run final {
    pugi::xml_node node;
    std::uint32_t begin{0};
    std::uint32_t end{0};
  };

  static constexpr const char *rows_repeated = "table:number-rows-repeated";
  static constexpr const char *columns_repeated =
      "table:number-columns-repeated";

  /// The rows from @p row on move down, and so does every reference to them
  /// on every sheet. A trailing run of empty rows gives up as many, so the
  /// extent stays.
  void sheet_insert_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    const pugi::xml_node sheet_node = get_node(element_id);
    const std::vector<Run> runs = row_runs(sheet_node);
    const formula::SheetEdit edit{
        .sheet = sheet_name(element_id), .index = row, .count = count};
    const std::vector<Merge> merges = merges_across(runs, edit);
    const Run *trailing = !runs.empty() && row_states_nothing(runs.back().node)
                              ? &runs.back()
                              : nullptr;
    const std::uint32_t stated_end = trailing != nullptr ? trailing->begin
                                     : runs.empty()      ? 0
                                                         : runs.back().end;
    const std::uint64_t moved_end = std::uint64_t{stated_end} + count;
    if (row < stated_end && moved_end > row_limit) {
      throw UnsupportedOperation();
    }

    const std::vector<SheetPosition> touched =
        move_references(sheet_node.parent(), edit);

    resize_merges(merges, edit);
    if (row < stated_end) {
      const pugi::xml_node at = cut(row_runs(sheet_node), row, rows_repeated);
      const pugi::xml_node added =
          at.parent().insert_child_before("table:table-row", at);
      set_repeat(added, rows_repeated, count);
      append_cells_below(
          added, merges,
          m_registry->sheet_element_at(element_id).dimensions.columns);
      if (trailing != nullptr) {
        const std::uint32_t kept = trailing->end - trailing->begin;
        if (kept > count) {
          set_repeat(trailing->node, rows_repeated, kept - count);
        } else {
          remove_run(trailing->node);
        }
      }
    }

    reindex_sheet(*m_registry, element_id);
    drop_moved_results(touched);
  }

  /// The rows from @p row on are removed, and the rows below and every
  /// reference to them move up.
  void sheet_delete_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    const pugi::xml_node sheet_node = get_node(element_id);
    const std::vector<Run> runs = row_runs(sheet_node);
    const std::uint32_t end = static_cast<std::uint32_t>(
        std::min<std::uint64_t>(static_cast<std::uint64_t>(row) + count,
                                std::numeric_limits<std::uint32_t>::max()));
    const formula::SheetEdit edit{.sheet = sheet_name(element_id),
                                  .index = row,
                                  .count = count,
                                  .insert = false};
    const std::vector<Merge> merges = merges_across(runs, edit);

    const std::vector<SheetPosition> touched =
        move_references(sheet_node.parent(), edit);

    resize_merges(merges, edit);
    if (const std::uint32_t rows_end = runs.empty() ? 0 : runs.back().end;
        row < rows_end) {
      // the far end first: the cut at `row` then reads the runs as they are
      if (end < rows_end) {
        cut(row_runs(sheet_node), end, rows_repeated);
      }
      cut(row_runs(sheet_node), row, rows_repeated);
      std::vector<Run> removed;
      for (const Run &run : row_runs(sheet_node)) {
        if (run.begin >= row && run.begin < end) {
          removed.push_back(run);
        }
      }
      retire_cells(element_id, removed);
      for (const Run &run : removed) {
        remove_run(run.node);
      }
    }

    reindex_sheet(*m_registry, element_id);
    drop_moved_results(touched);
  }

  /// Every row is cut at @p column and gets as many empty cells there, and so
  /// are the column declarations. A row, or the declarations, ending in a run
  /// that states nothing gives up as many, so the extent stays.
  void sheet_insert_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    const pugi::xml_node sheet_node = get_node(element_id);
    const std::vector<Run> rows = row_runs(sheet_node);
    const formula::SheetEdit edit{.sheet = sheet_name(element_id),
                                  .axis = formula::Axis::column,
                                  .index = column,
                                  .count = count};
    const std::vector<Merge> merges = merges_across(rows, edit);
    std::uint32_t stated_end = 0;
    for (const Run &row : rows) {
      for (const Run &cell : cell_runs(row.node)) {
        if (!states_nothing(cell.node)) {
          stated_end = std::max(stated_end, cell.end);
        }
      }
    }
    if (column < stated_end &&
        std::uint64_t{stated_end} + count > column_limit) {
      throw UnsupportedOperation();
    }

    const std::vector<SheetPosition> touched =
        move_references(sheet_node.parent(), edit);

    resize_merges(merges, edit);
    for (const Run &row : rows) {
      const bool covered = std::ranges::any_of(merges, [&](const Merge &merge) {
        return merge.rows.begin < row.end && merge.rows.end > row.begin;
      });
      insert_run(cell_runs(row.node),
                 covered ? "table:covered-table-cell" : "table:table-cell",
                 column, count);
    }
    insert_run(column_runs(sheet_node), "table:table-column", column, count);

    reindex_sheet(*m_registry, element_id);
    drop_moved_results(touched);
  }

  /// Every row loses its cells from @p column on, and the declarations lose
  /// theirs.
  void sheet_delete_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    const pugi::xml_node sheet_node = get_node(element_id);
    const std::vector<Run> rows = row_runs(sheet_node);
    const std::uint32_t end = static_cast<std::uint32_t>(
        std::min<std::uint64_t>(std::uint64_t{column} + count,
                                std::numeric_limits<std::uint32_t>::max()));
    const formula::SheetEdit edit{.sheet = sheet_name(element_id),
                                  .axis = formula::Axis::column,
                                  .index = column,
                                  .count = count,
                                  .insert = false};
    const std::vector<Merge> merges = merges_across(rows, edit);

    const std::vector<SheetPosition> touched =
        move_references(sheet_node.parent(), edit);

    resize_merges(merges, edit);
    std::vector<Run> removed;
    for (const Run &row : rows) {
      const auto cells =
          cut_out([&] { return cell_runs(row.node); }, column, end);
      removed.insert(removed.end(), cells.begin(), cells.end());
    }
    retire_cells(element_id, removed);
    for (const Run &cell : removed) {
      cell.node.parent().remove_child(cell.node);
    }
    for (const Run &row : rows) {
      // [ODF 1.2] 9.1.3: a row states at least one cell.
      if (cell_runs(row.node).empty()) {
        append_empty_cells(row.node, 1);
      }
    }
    for (const Run &declaration :
         cut_out([&] { return column_runs(sheet_node); }, column, end)) {
      remove_run(declaration.node);
    }
    if (column_runs(sheet_node).empty()) {
      insert_ordered(sheet_node, "table:table-column", after_columns);
    }

    reindex_sheet(*m_registry, element_id);
    drop_moved_results(touched);
  }

  /// The columns of a LibreOffice sheet, which keeps a cell in `XFD` and drops
  /// one past it.
  static constexpr std::uint32_t column_limit = 16384;

  /// Puts a run of @p count plain @p name nodes at @p at, where @p runs reach
  /// it. A last run stating nothing gives up as many, so the extent stays.
  static void insert_run(const std::vector<Run> &runs, const char *name,
                         const std::uint32_t at, const std::uint32_t count) {
    const pugi::xml_node next = cut(runs, at, columns_repeated);
    if (!next) {
      return;
    }
    set_repeat(next.parent().insert_child_before(name, next), columns_repeated,
               count);
    // a cut keeps the last node last
    const pugi::xml_node last = runs.back().node;
    if (!states_nothing(last)) {
      return;
    }
    if (const std::uint32_t kept = last.attribute(columns_repeated).as_uint(1);
        kept > count) {
      set_repeat(last, columns_repeated, kept - count);
    } else {
      remove_run(last);
    }
  }

  /// The runs between @p at and @p end, cut out of the ones reaching over
  /// either, for the caller to remove.
  static std::vector<Run> cut_out(const std::function<std::vector<Run>()> &runs,
                                  const std::uint32_t at,
                                  const std::uint32_t end) {
    // the far end first: the cut at `at` then reads the runs as they are
    cut(runs(), end, columns_repeated);
    cut(runs(), at, columns_repeated);
    std::vector<Run> result;
    for (const Run &run : runs()) {
      if (run.begin >= at && run.begin < end) {
        result.push_back(run);
      }
    }
    return result;
  }

  /// Moves content and chart references; reads all affected parts before
  /// writing.
  [[nodiscard]] std::vector<SheetPosition>
  move_references(const pugi::xml_node spreadsheet,
                  const formula::SheetEdit &edit) const {
    std::vector<pugi::xml_node> objects;
    try {
      for (const pugi::xpath_node object :
           spreadsheet.select_nodes("//draw:object[@xlink:href]")) {
        const AbsPath path = Path(object.node().attribute("xlink:href").value())
                                 .make_absolute()
                                 .join(RelPath("content.xml"));
        // an embedded spreadsheet reads its own sheets
        if (const pugi::xml_node root = m_document->part(path);
            root.child("office:body").child("office:chart")) {
          objects.push_back(root);
        }
      }
    } catch (const std::exception &) {
      throw UnsupportedOperation(); // a part that does not parse
    }
    const pugi::xml_node styles = m_document->part(AbsPath("/styles.xml"));
    check_formula_syntax(part_root(spreadsheet));
    check_formula_syntax(styles);
    for (const pugi::xml_node object : objects) {
      check_formula_syntax(object);
    }
    std::vector<SheetPosition> touched =
        move_sheet_references(spreadsheet, edit);
    move_object_references(styles, edit);
    for (const pugi::xml_node object : objects) {
      move_object_references(object, edit);
    }
    return touched;
  }

  /// The rows of a LibreOffice sheet; ODF states no grid.
  static constexpr std::uint32_t row_limit = 1048576;

  static std::vector<Run> row_runs(const pugi::xml_node sheet_node) {
    std::vector<Run> result;
    std::uint32_t row = 0;
    for_each_table_row(sheet_node, [&](const pugi::xml_node node) {
      const std::uint32_t end =
          row + node.attribute("table:number-rows-repeated").as_uint(1);
      result.push_back({.node = node, .begin = row, .end = end});
      row = end;
    });
    return result;
  }

  static std::vector<Run> column_runs(const pugi::xml_node sheet_node) {
    std::vector<Run> result;
    std::uint32_t column = 0;
    for_each_table_column(sheet_node, [&](const pugi::xml_node node) {
      const std::uint32_t end =
          column + node.attribute(columns_repeated).as_uint(1);
      result.push_back({.node = node, .begin = column, .end = end});
      column = end;
    });
    return result;
  }

  /// The cells of @p row, a covered one too, since it holds a position.
  static std::vector<Run> cell_runs(const pugi::xml_node row) {
    std::vector<Run> result;
    std::uint32_t column = 0;
    for (const pugi::xml_node node : row.children()) {
      if (node.type() != pugi::node_element) {
        continue;
      }
      const std::uint32_t end =
          column + node.attribute(columns_repeated).as_uint(1);
      result.push_back({.node = node, .begin = column, .end = end});
      column = end;
    }
    return result;
  }

  /// A merged cell, and the rows and columns it is over.
  struct Merge final {
    pugi::xml_node node;
    Run rows;
    Run columns;
  };

  /// The merged cells an edit of the rows or columns from @p at on goes
  /// through, which grow or shrink with it.
  /// @throws UnsupportedOperation where a delete takes the first row or column
  /// of one and not all of it.
  static std::vector<Merge> merges_across(const std::vector<Run> &rows,
                                          const formula::SheetEdit &edit) {
    const std::uint64_t end = std::uint64_t{edit.index} + edit.count;
    std::vector<Merge> result;
    for (const Run &row : rows) {
      for (const Run &cell : cell_runs(row.node)) {
        const Merge merge{
            .node = cell.node,
            .rows = {.node = row.node,
                     .begin = row.begin,
                     .end = row.end - 1 + spanned_(cell.node, true)},
            .columns = {.node = cell.node,
                        .begin = cell.begin,
                        .end = cell.end - 1 + spanned_(cell.node, false)}};
        const bool along_rows = edit.axis == formula::Axis::row;
        if (spanned_(cell.node, along_rows) <= 1) {
          continue;
        }
        const Run &along = along_rows ? merge.rows : merge.columns;
        if (along.begin < edit.index && along.end > edit.index) {
          result.push_back(merge);
        } else if (!edit.insert && along.begin >= edit.index &&
                   along.begin < end && along.end > end) {
          throw UnsupportedOperation();
        }
      }
    }
    return result;
  }

  /// Grows or shrinks @p merges with @p edit.
  static void resize_merges(const std::vector<Merge> &merges,
                            const formula::SheetEdit &edit) {
    const bool along_rows = edit.axis == formula::Axis::row;
    for (const Merge &merge : merges) {
      const std::uint32_t span = spanned_(merge.node, along_rows);
      const std::uint32_t left =
          (along_rows ? merge.rows : merge.columns).end - edit.index;
      set_spanned_(merge.node, along_rows,
                   edit.insert ? span + edit.count
                               : span - std::min(left, edit.count));
    }
  }

  /// Fills @p row with empty cells, covered ones below @p merges.
  static void append_cells_below(pugi::xml_node row, std::vector<Merge> merges,
                                 const std::uint32_t columns) {
    std::ranges::sort(merges, {},
                      [](const Merge &merge) { return merge.columns.begin; });
    std::uint32_t column = 0;
    for (const Merge &merge : merges) {
      if (merge.columns.begin > column) {
        append_empty_cells(row, merge.columns.begin - column);
      }
      set_repeat(row.append_child("table:covered-table-cell"), columns_repeated,
                 merge.columns.end - merge.columns.begin);
      column = merge.columns.end;
    }
    if (columns > column) {
      append_empty_cells(row, columns - column);
    }
  }

  /// Whether @p cell states no more than a style. A covered one belongs to a
  /// merged cell.
  static bool states_nothing(const pugi::xml_node cell) {
    return std::string_view(cell.name()) != "table:covered-table-cell" &&
           !cell.first_child() && !cell.attribute("office:value-type") &&
           !cell.attribute("table:formula") &&
           cell.attribute("table:number-rows-spanned").as_uint(1) <= 1 &&
           cell.attribute("table:number-columns-spanned").as_uint(1) <= 1;
  }

  /// Whether @p row states no more than styles.
  static bool row_states_nothing(const pugi::xml_node row) {
    return std::ranges::all_of(cell_runs(row), [](const Run &run) {
      return states_nothing(run.node);
    });
  }

  /// The node whose run starts at @p at, cut out of the run @p at falls
  /// inside. Null past the runs. The caller reindexes.
  static pugi::xml_node cut(const std::vector<Run> &runs,
                            const std::uint32_t at, const char *repeated) {
    for (const Run &run : runs) {
      if (at >= run.end) {
        continue;
      }
      if (run.begin < at) {
        set_repeat(run.node.parent().insert_copy_before(run.node, run.node),
                   repeated, at - run.begin);
        set_repeat(run.node, repeated, run.end - at);
      }
      return run.node;
    }
    return {};
  }

  /// Retires old cell ids before their DOM addresses can be reused.
  void retire_cells(const ElementIdentifier sheet_id,
                    const std::span<const Run> runs) const {
    std::unordered_set<const void *> removed;
    for (const Run &run : runs) {
      if (std::string_view(run.node.name()) == "table:table-row") {
        for (const pugi::xml_node cell :
             run.node.children("table:table-cell")) {
          removed.insert(cell.internal_object());
        }
      } else {
        removed.insert(run.node.internal_object());
      }
    }
    for (auto &cell : m_registry->sheet_element_at(sheet_id).cells) {
      if (cell.element_id != null_element_id &&
          removed.contains(cell.node.internal_object())) {
        m_registry->invalidate(cell.element_id);
        cell.element_id = null_element_id;
      }
    }
  }

  /// Removes @p node, and a grouping element it leaves empty.
  static void remove_run(pugi::xml_node node) {
    for (pugi::xml_node parent = node.parent();;) {
      parent.remove_child(node);
      if (std::string_view(parent.name()) == "table:table" ||
          parent.find_child([](const pugi::xml_node child) {
            return child.type() == pugi::node_element;
          })) {
        return;
      }
      node = parent;
      parent = node.parent();
    }
  }

  /// Points @p attribute of @p node at @p base with the delta applied.
  void restyle(pugi::xml_node node, const char *attribute, const char *base,
               const TableCellStyle &cell_style, const TextStyle &text_style) {
    const std::string name = m_document->style_registry().create_cell_style(
        automatic_styles_of(node), base, cell_style, text_style);
    pugi::xml_attribute target = node.attribute(attribute);
    if (!target) {
      target = node.append_attribute(attribute);
    }
    target.set_value(name.c_str());
  }

  /// Cuts a run of cells that state no style where the default of their
  /// column changes, and restyles each part from that default.
  void restyle_by_column(const ElementRegistry::Sheet &sheet,
                         pugi::xml_node cell, const std::uint32_t begin,
                         const std::uint32_t repeated,
                         const TableCellStyle &cell_style,
                         const TextStyle &text_style) {
    std::vector<std::pair<std::uint32_t, std::string>> parts;
    for (std::uint32_t column = begin; column < begin + repeated;) {
      const ElementRegistry::Sheet::Column *entry = sheet.column(column);
      const std::uint32_t end = entry == nullptr
                                    ? begin + repeated
                                    : std::min(entry->end, begin + repeated);
      const std::string base =
          entry == nullptr
              ? std::string()
              : entry->node.attribute("table:default-cell-style-name").value();
      if (!parts.empty() && parts.back().second == base) {
        parts.back().first += end - column;
      } else {
        parts.emplace_back(end - column, base);
      }
      column = end;
    }

    pugi::xml_node part = cell;
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (i > 0) {
        part = part.parent().insert_copy_after(part, part);
      }
      set_repeat(part, "table:number-columns-repeated", parts[i].first);
      restyle(part, "table:style-name", parts[i].second.c_str(), cell_style,
              text_style);
    }
  }

  /// The node of @p row alone, cut out of its run or stated past the last.
  [[nodiscard]] pugi::xml_node claim_row(const ElementIdentifier sheet_id,
                                         const std::uint32_t row) const {
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(sheet_id);
    if (sheet.row(row) != nullptr) {
      return split_row_at(sheet, row);
    }
    const pugi::xml_node sheet_node = get_node(sheet_id);
    const std::uint32_t rows_end =
        sheet.rows.empty() ? 0 : sheet.rows.back().end;
    if (row > rows_end) {
      pugi::xml_node filler =
          insert_ordered(sheet_node, "table:table-row", after_rows);
      set_repeat(filler, "table:number-rows-repeated", row - rows_end);
      append_empty_cells(filler, sheet.dimensions.columns);
    }
    const pugi::xml_node row_node =
        insert_ordered(sheet_node, "table:table-row", after_rows);
    append_empty_cells(row_node, sheet.dimensions.columns);
    return row_node;
  }

  /// The sheets of the document in the order an operation names them by.
  [[nodiscard]] std::vector<ElementIdentifier> sheets_() const {
    std::vector<ElementIdentifier> result;
    for (ElementIdentifier id = element_first_child(m_document->root_element());
         id != null_element_id; id = element_next_sibling(id)) {
      if (element_type(id) == ElementType::sheet) {
        result.push_back(id);
      }
    }
    return result;
  }

  /// A write leaves every formula reading it computing an old input, and ODF
  /// states no switch asking a reader to recompute, so the cached result goes
  /// instead. A formula the graph could read no position out of
  /// (`SheetDependencies::unresolved`) keeps its result: nothing links it to
  /// the write.
  void drop_stale_results(const ElementIdentifier sheet_id,
                          const std::uint32_t column, const std::uint32_t row) {
    const std::vector<ElementIdentifier> sheets = sheets_();
    if (const auto written = std::ranges::find(sheets, sheet_id);
        written != sheets.end()) {
      drop_results(m_edits.dependencies().dependents(
          {SheetPosition(static_cast<std::uint32_t>(written - sheets.begin()),
                         TablePosition(column, row))}));
    }
  }

  /// Rebuilds dependencies after a structural edit and invalidates @p touched
  /// formulas and their dependents.
  void drop_moved_results(std::vector<SheetPosition> touched) {
    m_edits.note_moved();
    const std::vector<SheetPosition> dependents =
        m_edits.dependencies().dependents(touched);
    touched.insert(touched.end(), dependents.begin(), dependents.end());
    drop_results(touched);
  }

  void drop_results(const std::vector<SheetPosition> &positions) {
    const std::vector<ElementIdentifier> sheets = sheets_();
    for (const SheetPosition &position : positions) {
      if (position.sheet >= sheets.size()) {
        continue;
      }
      if (const ElementRegistry::Sheet::Cell *cell =
              m_registry->sheet_element_at(sheets[position.sheet])
                  .cell(position.cell.column, position.cell.row);
          cell != nullptr) {
        drop_cell_result(*cell);
      }
    }
  }

  /// Takes what the cell states about a result away, and nothing else: the
  /// formula, the cell's style and a drawing anchored in it stay.
  void drop_cell_result(const ElementRegistry::Sheet::Cell &cell) {
    pugi::xml_node node = cell.node;
    remove_value_attributes(node);
    if (cell.element_id == null_element_id) {
      return;
    }

    // collected first, because removing one relinks the chain the walk is on
    std::vector<ElementIdentifier> paragraphs;
    for (ElementIdentifier child = element_first_child(cell.element_id);
         child != null_element_id; child = element_next_sibling(child)) {
      if (element_type(child) == ElementType::paragraph) {
        paragraphs.push_back(child);
      }
    }
    for (const ElementIdentifier paragraph : paragraphs) {
      TreeEditor(*m_registry).discard(paragraph);
    }
  }

  [[nodiscard]] TableStyle
  sheet_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_style;
  }
  [[nodiscard]] TableColumnStyle
  sheet_column_style(const ElementIdentifier element_id,
                     const std::uint32_t column) const override {
    const ElementRegistry::Sheet &sheet_registry =
        m_registry->sheet_element_at(element_id);
    const pugi::xml_node column_node = sheet_registry.column_node(column);
    if (const pugi::xml_attribute attr =
            column_node.attribute("table:style-name");
        attr) {
      if (const Style *style = m_document->style_registry().style(attr.value());
          style != nullptr) {
        return style->resolved().table_column_style;
      }
    }
    return {};
  }
  [[nodiscard]] TableRowStyle
  sheet_row_style(const ElementIdentifier element_id,
                  const std::uint32_t row) const override {
    const ElementRegistry::Sheet &sheet_registry =
        m_registry->sheet_element_at(element_id);
    const pugi::xml_node row_node = sheet_registry.row_node(row);
    if (const pugi::xml_attribute attr =
            row_node.attribute("table:style-name")) {
      if (const Style *style = m_document->style_registry().style(attr.value());
          style != nullptr) {
        return style->resolved().table_row_style;
      }
    }
    return {};
  }
  [[nodiscard]] TableCellStyle
  sheet_cell_style(const ElementIdentifier element_id,
                   const std::uint32_t column,
                   const std::uint32_t row) const override {
    const ElementIdentifier cell_id = sheet_cell(element_id, column, row);
    return get_partial_cell_style(element_id, cell_id, {column, row})
        .table_cell_style;
  }

  /// [ODF 1.2] 19.684 `table:number-matrix-columns-spanned`.
  [[nodiscard]] std::optional<TableDimensions>
  sheet_cell_array_span(const ElementIdentifier element_id) const override {
    if (m_registry->sheet_cell_element(element_id) == nullptr) {
      return std::nullopt;
    }
    const pugi::xml_node node = get_node(element_id);
    const pugi::xml_attribute columns =
        node.attribute("table:number-matrix-columns-spanned");
    if (!columns || !node.attribute("table:formula")) {
      return std::nullopt;
    }
    return TableDimensions(
        node.attribute("table:number-matrix-rows-spanned").as_uint(1),
        columns.as_uint(1));
  }

  [[nodiscard]] std::optional<std::string>
  sheet_number_format(const ElementIdentifier element_id,
                      const std::uint32_t column,
                      const std::uint32_t row) const override {
    return data_style_code(element_id, sheet_cell(element_id, column, row),
                           {column, row});
  }

  [[nodiscard]] TablePosition
  sheet_cell_position(const ElementIdentifier element_id) const override {
    if (positional_id::holds(element_id)) {
      return {positional_id::column_of(element_id),
              positional_id::row_of(element_id)};
    }
    return m_registry->sheet_cell_element_at(element_id).position;
  }
  [[nodiscard]] bool
  sheet_cell_is_covered(const ElementIdentifier element_id) const override {
    return std::strcmp(get_node(element_id).name(),
                       "table:covered-table-cell") == 0;
  }
  [[nodiscard]] TableDimensions
  sheet_cell_span(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return {node.attribute("table:number-rows-spanned").as_uint(1),
            node.attribute("table:number-columns-spanned").as_uint(1)};
  }
  [[nodiscard]] ValueType
  sheet_cell_value_type(const ElementIdentifier element_id) const override {
    return value_type_of(get_node(element_id));
  }
  /// The code of the cell's data style. Nothing for a cell the file does not
  /// state, which takes its style from its row or column.
  [[nodiscard]] std::optional<std::string>
  sheet_cell_number_format(const ElementIdentifier element_id) const override {
    if (m_registry->sheet_cell_element(element_id) == nullptr) {
      return std::nullopt;
    }
    return data_style_code(element_parent(element_id), element_id,
                           sheet_cell_position(element_id));
  }
  /// [ODF 1.2] 19.386 `office:value`, 19.642 `table:formula`. A date and a
  /// time state days since 1899-12-30; a boolean states 1 or 0.
  [[nodiscard]] CellValue
  sheet_cell_value(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);

    CellValue result = CellValue(sheet_cell_value_type(element_id));
    if (const std::optional<double> number =
            result.type() == ValueType::date
                ? date_days(node.attribute("office:date-value").value())
            : result.type() == ValueType::time
                ? duration_days(node.attribute("office:time-value").value())
                : util::number::parse(node.attribute("office:value").value());
        number.has_value()) {
      result = result.with_number(*number);
    }
    if (result.type() == ValueType::boolean) {
      const bool set =
          std::strcmp("true", node.attribute("office:boolean-value").value()) ==
          0;
      result = result.with_number(set ? 1 : 0);
    }
    if (const pugi::xml_attribute formula = node.attribute("table:formula")) {
      result = result.with_formula(formula.value());
    }
    if (const std::optional<std::string> text =
            uncached_text(element_id, result);
        text.has_value()) {
      result = result.with_text(*text);
    }
    return result;
  }

  /// LibreOffice formats the value of a cell saved without its text when it
  /// loads the file.
  [[nodiscard]] std::optional<std::string>
  uncached_text(const ElementIdentifier element_id,
                const CellValue &value) const {
    if (!value.has_number() ||
        (value.type() != ValueType::float_number &&
         value.type() != ValueType::date && value.type() != ValueType::time &&
         value.type() != ValueType::boolean)) {
      return std::nullopt;
    }
    if (states_text(get_node(element_id))) {
      return std::nullopt;
    }
    if (value.type() == ValueType::boolean) {
      return value.number() != 0 ? "TRUE" : "FALSE";
    }
    if (std::optional<std::string> shown =
            shown_value(element_parent(element_id), element_id,
                        sheet_cell_position(element_id), value);
        shown.has_value()) {
      return shown;
    }
    if (value.type() != ValueType::float_number) {
      return std::nullopt;
    }
    return number_format::Format().format(
        value.number(), number_format::Epoch::from_1900,
        number_format::symbols_of(m_document->locale().value_or("")));
  }

  [[nodiscard]] PageLayout
  master_page_page_layout(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute attribute =
            node.attribute("style:page-layout-name");
        attribute) {
      return m_document->style_registry().page_layout(attribute.value());
    }
    return {};
  }

  [[nodiscard]] ElementIdentifier
  master_page_header(const ElementIdentifier element_id) const override {
    return master_page_child(element_id, "style:header");
  }

  [[nodiscard]] ElementIdentifier
  master_page_footer(const ElementIdentifier element_id) const override {
    return master_page_child(element_id, "style:footer");
  }

  [[nodiscard]] ElementIdentifier
  master_page_first_header(const ElementIdentifier element_id) const override {
    if (const ElementIdentifier header =
            master_page_child(element_id, "style:header-first");
        header != null_element_id) {
      return header;
    }
    return master_page_child(element_id, "loext:header-first");
  }

  [[nodiscard]] ElementIdentifier
  master_page_first_footer(const ElementIdentifier element_id) const override {
    if (const ElementIdentifier footer =
            master_page_child(element_id, "style:footer-first");
        footer != null_element_id) {
      return footer;
    }
    return master_page_child(element_id, "loext:footer-first");
  }

  [[nodiscard]] ElementIdentifier
  master_page_next(const ElementIdentifier element_id) const override {
    if (const pugi::xml_attribute next =
            get_node(element_id).attribute("style:next-style-name")) {
      return m_document->style_registry().master_page(next.value());
    }
    return null_element_id;
  }

  /// The child of a master page parsed from the node named @p name.
  [[nodiscard]] ElementIdentifier
  master_page_child(const ElementIdentifier element_id,
                    const char *name) const {
    for (ElementIdentifier child = element_first_child(element_id);
         child != null_element_id; child = element_next_sibling(child)) {
      if (std::strcmp(get_node(child).name(), name) == 0) {
        return child;
      }
    }
    return null_element_id;
  }

  [[nodiscard]] TextStyle
  line_break_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ElementIdentifier
  paragraph_split(const ElementIdentifier element_id,
                  const ElementIdentifier after_id) override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.split(element_id, after_id);
    // the new paragraph opens an item of its own; a header has no marker
    if (const ElementIdentifier item_id = element_parent(element_id);
        element_type(item_id) == ElementType::list_item &&
        std::strcmp(get_node(item_id).name(), "text:list-header") != 0) {
      pugi::xml_node copy = get_node(editor.split(item_id, element_id));
      // a start value would restart the counter, and an id is unique
      copy.remove_attribute("text:start-value");
      copy.remove_attribute("xml:id");
      m_document->renumber_lists();
    }
    keep_spaces(element_id);
    keep_spaces(next_id);
    return next_id;
  }

  void paragraph_merge_next(const ElementIdentifier element_id) override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.next_across_lists(element_id);
    if (next_id == null_element_id ||
        element_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("no paragraph follows the one to merge into");
    }
    const auto by_text = [](const std::pair<const char *, std::string> &each) {
      return std::pair<std::string_view, std::string_view>(each);
    };
    // as in LibreOffice, each part keeps what its paragraph states itself
    if (!std::ranges::equal(own_text_formatting_(element_id),
                            own_text_formatting_(next_id), {}, by_text,
                            by_text)) {
      text_formatting_to_content_(element_id);
      text_formatting_to_content_(next_id);
    }
    editor.merge(element_id, next_id);
    keep_spaces(element_id);
    m_document->renumber_lists();
  }

  [[nodiscard]] std::vector<std::pair<const char *, std::string>>
  own_text_formatting_(const ElementIdentifier element_id) const {
    return m_document->style_registry().own_text_formatting(
        get_node(element_id).attribute("text:style-name").value());
  }

  /// Moves the text formatting the paragraph @p element_id states itself to a
  /// span around all it holds.
  void text_formatting_to_content_(const ElementIdentifier element_id) {
    const std::vector<std::pair<const char *, std::string>> formatting =
        own_text_formatting_(element_id);
    if (formatting.empty()) {
      return;
    }
    StyleRegistry &styles = m_document->style_registry();
    pugi::xml_node node = get_node(element_id);
    const pugi::xml_node automatic_styles = automatic_styles_of(node);
    if (m_registry->holds_any(element_id)) {
      const TreeEditor editor(*m_registry);
      const ElementIdentifier span_id =
          editor.append_new(element_id, "text:span", ElementType::span);
      pugi::xml_node span = get_node(span_id);
      span.append_attribute("text:style-name")
          .set_value(styles
                         .create_fixed_style(automatic_styles, "odrText",
                                             "text", "style:text-properties",
                                             formatting)
                         .c_str());
      // nodes no element stands for come along
      while (node.first_child() != span) {
        span.append_move(node.first_child());
      }
      m_registry->unlink_child(span_id);
      m_registry->move_children(element_id, span_id);
      m_registry->append_child(element_id, span_id);
    }
    node.attribute("text:style-name")
        .set_value(
            styles
                .create_textless_style(
                    automatic_styles, node.attribute("text:style-name").value())
                .c_str());
  }

  void paragraph_unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) override {
    TreeEditor(*m_registry)
        .unmerge(element_id, after_id, next_id,
                 [this](const ElementIdentifier id) {
                   return !element_is_editable(id);
                 });
    keep_spaces(element_id);
    keep_spaces(next_id);
    m_document->renumber_lists();
  }

  [[nodiscard]] ElementIdentifier
  paragraph_insert_after(const ElementIdentifier element_id) override {
    return TreeEditor(*m_registry).insert_sibling_after(element_id);
  }

  [[nodiscard]] ElementIdentifier
  paragraph_insert_stroke(const ElementIdentifier element_id,
                          const abstract::NewStroke &stroke) override {
    if (m_document->document_type() != DocumentType::text) {
      throw UnsupportedOperation();
    }
    const double hang = paragraph_hang_(element_id, KnownUnit::point);
    abstract::NewStroke placed = stroke;
    for (std::size_t i = 0; i < placed.points.size(); i += 2) {
      placed.points[i] += hang;
    }
    // past the drawings that lead the paragraph, to lie over them
    ElementIdentifier last_id = null_element_id;
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id && element_type(id) == ElementType::frame &&
         frame_anchor_type(id) == AnchorType::at_paragraph;
         id = element_next_sibling(id)) {
      last_id = id;
    }
    pugi::xml_node paragraph = get_node(element_id);
    pugi::xml_node path =
        last_id == null_element_id
            ? paragraph.prepend_child("draw:path")
            : paragraph.insert_child_after("draw:path", get_node(last_id));
    path.append_attribute("text:anchor-type").set_value("paragraph");
    write_stroke(
        path,
        m_document->style_registry().create_stroke_style(
            automatic_styles_of(path), stroke.color, stroke.width, true),
        placed);
    const ElementIdentifier frame = parse_tree(*m_registry, path);
    if (last_id == null_element_id) {
      m_registry->prepend_child(element_id, frame);
    } else {
      m_registry->insert_sibling_after(last_id, frame);
    }
    return frame;
  }

  /// A `table:table` styled to the text width, its columns of one width and
  /// its cells with plain borders, each holding an empty `text:p`.
  [[nodiscard]] ElementIdentifier
  paragraph_insert_table_before(const ElementIdentifier element_id,
                                const std::uint32_t rows,
                                const std::uint32_t columns) override {
    pugi::xml_node paragraph = get_node(element_id);
    const pugi::xml_node styles = automatic_styles_of(paragraph);
    StyleRegistry &registry = m_document->style_registry();
    const double width = util::document::text_width_cm(
        text_root_page_layout(m_document->root_element()));
    using Attributes = std::vector<std::pair<const char *, std::string>>;
    const std::string table_style = registry.create_fixed_style(
        styles, "odrTable", "table", "style:table-properties",
        Attributes{
            {"style:width", length_string(Measure(width, DynamicUnit("cm")))},
            {"table:align", "margins"}});
    const std::string column_style = registry.create_fixed_style(
        styles, "odrTableColumn", "table-column",
        "style:table-column-properties",
        Attributes{
            {"style:column-width",
             length_string(Measure(width / columns, DynamicUnit("cm")))}});
    const std::string cell_style = registry.create_fixed_style(
        styles, "odrTableCell", "table-cell", "style:table-cell-properties",
        Attributes{{"fo:padding", "0.097cm"},
                   {"fo:border", "0.5pt solid #000000"}});

    std::string name;
    for (std::uint32_t number = 1;
         name.empty() ||
         paragraph.root()
             .select_node(("//table:table[@table:name='" + name + "']").c_str())
             .node();
         ++number) {
      name = "Table" + std::to_string(number);
    }

    pugi::xml_node table =
        paragraph.parent().insert_child_before("table:table", paragraph);
    table.append_attribute("table:name").set_value(name.c_str());
    table.append_attribute("table:style-name").set_value(table_style.c_str());
    pugi::xml_node column = table.append_child("table:table-column");
    column.append_attribute("table:style-name").set_value(column_style.c_str());
    if (columns > 1) {
      column.append_attribute("table:number-columns-repeated")
          .set_value(columns);
    }
    for (std::uint32_t row = 0; row < rows; ++row) {
      pugi::xml_node cells = table.append_child("table:table-row");
      for (std::uint32_t cell = 0; cell < columns; ++cell) {
        pugi::xml_node node = cells.append_child("table:table-cell");
        node.append_attribute("table:style-name").set_value(cell_style.c_str());
        node.append_attribute("office:value-type").set_value("string");
        node.append_child("text:p");
      }
    }

    const ElementIdentifier table_id = parse_tree(*m_registry, table);
    m_registry->insert_sibling_before(element_id, table_id);
    return table_id;
  }

  [[nodiscard]] std::optional<ParagraphList>
  paragraph_list(const ElementIdentifier element_id) const override {
    return odf::paragraph_list(*m_registry, element_id);
  }

  void paragraph_set_list(const ElementIdentifier element_id,
                          const std::optional<ParagraphList> &list) override {
    set_paragraph_list(*m_registry, m_document->style_registry(), element_id,
                       list);
    m_document->renumber_lists();
  }

  [[nodiscard]] std::optional<std::uint32_t>
  paragraph_list_start(const ElementIdentifier element_id) const override {
    return odf::paragraph_list_start(*m_registry, element_id);
  }

  void
  paragraph_set_list_start(const ElementIdentifier element_id,
                           const std::optional<std::uint32_t> start) override {
    set_paragraph_list_start(*m_registry, m_document->style_registry(),
                             element_id, start);
    m_document->renumber_lists();
  }

  void paragraph_set_list_label(const ElementIdentifier element_id,
                                const ListLabel &label) override {
    set_paragraph_list_label(*m_registry, m_document->style_registry(),
                             element_id, label);
    m_document->renumber_lists();
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).paragraph_style;
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  [[nodiscard]] TextStyle paragraph_shared_text_style(
      const ElementIdentifier element_id) const override {
    const ElementIdentifier parent_id = element_parent(element_id);
    TextStyle result = parent_id == null_element_id
                           ? TextStyle()
                           : get_intermediate_style(parent_id).text_style;
    result.override(m_document->style_registry().shared_text_style(
        get_node(element_id).attribute("text:style-name").value()));
    return result;
  }
  [[nodiscard]] std::string
  paragraph_marker(const ElementIdentifier element_id) const override {
    return m_registry->list_marker(element_id).text;
  }
  [[nodiscard]] ElementIdentifier
  paragraph_master_page(const ElementIdentifier element_id) const override {
    const char *style_name = get_style_name(element_id);
    return style_name == nullptr
               ? null_element_id
               : m_document->style_registry().master_page_of_style(style_name,
                                                                   true);
  }
  void paragraph_set_style(const ElementIdentifier element_id,
                           const ParagraphStyle &style) override {
    const double hang = paragraph_hang_(element_id, KnownUnit::centimetre);
    pugi::xml_node node = get_node(element_id);
    const std::string name =
        m_document->style_registry().create_paragraph_style(
            automatic_styles_of(node),
            node.attribute("text:style-name").value(), style);
    pugi::xml_attribute attribute = node.attribute("text:style-name");
    if (!attribute) {
      attribute = node.prepend_attribute("text:style-name");
    }
    attribute.set_value(name.c_str());
    keep_drawings_(element_id, hang);
  }
  void paragraph_remove_indents(const ElementIdentifier element_id,
                                const bool left,
                                const bool first_line) override {
    const double hang = paragraph_hang_(element_id, KnownUnit::centimetre);
    const pugi::xml_node node = get_node(element_id);
    if (pugi::xml_attribute style = node.attribute("text:style-name")) {
      style.set_value(m_document->style_registry()
                          .create_unindented_style(automatic_styles_of(node),
                                                   style.value(), left,
                                                   first_line)
                          .c_str());
    }
    keep_drawings_(element_id, hang);
  }

  [[nodiscard]] TextStyle
  span_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] std::string
  text_content(const ElementIdentifier element_id) const override {
    const ElementRegistry::Text &text_element =
        m_registry->text_element_at(element_id);

    const pugi::xml_node first = get_node(element_id);
    const pugi::xml_node end = text_element.last.next_sibling();

    std::string result;
    for (pugi::xml_node node = first; node != end; node = node.next_sibling()) {
      result += get_text(node);
    }
    return result;
  }
  void text_set_content(const ElementIdentifier element_id,
                        const std::string &text) override {
    rewrite_run(element_id, text);
    if (text.empty()) {
      keep_spaces(paragraph_of(element_id));
    }
  }

  void rewrite_run(const ElementIdentifier element_id,
                   const std::string &text) {
    ElementRegistry::Element &element = m_registry->element_at(element_id);
    ElementRegistry::Text &text_element =
        m_registry->text_element_at(element_id);

    const NodeSpan old_span{element.node, text_element.last};
    pugi::xml_node parent = old_span.first.parent();
    const NodeSpan new_span = write_text_nodes(parent, old_span.first, text);

    element.node = new_span.first;
    text_element.last = new_span.last;

    xml::remove_nodes(old_span);
  }

  /// The paragraph the inline @p element_id sits in, null where in none.
  [[nodiscard]] ElementIdentifier
  paragraph_of(const ElementIdentifier element_id) const {
    ElementIdentifier at_id = element_parent(element_id);
    while (at_id != null_element_id &&
           (element_type(at_id) == ElementType::span ||
            element_type(at_id) == ElementType::link)) {
      at_id = element_parent(at_id);
    }
    return at_id != null_element_id &&
                   element_type(at_id) == ElementType::paragraph
               ? at_id
               : null_element_id;
  }

  /// The runs under @p parent_id in order, null for what is no text.
  [[nodiscard]] std::vector<ElementIdentifier>
  runs_of(const ElementIdentifier parent_id) const {
    std::vector<ElementIdentifier> result;
    for (ElementIdentifier child_id = element_first_child(parent_id);
         child_id != null_element_id;
         child_id = element_next_sibling(child_id)) {
      switch (element_type(child_id)) {
      case ElementType::text:
        result.push_back(child_id);
        break;
      case ElementType::span:
      case ElementType::link: {
        const std::vector<ElementIdentifier> inner = runs_of(child_id);
        result.insert(result.end(), inner.begin(), inner.end());
      } break;
      case ElementType::bookmark:
        break;
      default:
        result.push_back(null_element_id);
        break;
      }
    }
    return result;
  }

  /// Writes as `text:s` the spaces an edit of @p paragraph_id left where
  /// [ODF 1.2] 6.1.2 drops them: at its ends, after another space and beside
  /// what is no text.
  void keep_spaces(const ElementIdentifier paragraph_id) {
    if (paragraph_id == null_element_id) {
      return;
    }
    struct Run final {
      ElementIdentifier id{null_element_id};
      std::string text;
    };
    // the ends of the paragraph count as what is no text
    std::vector<Run> runs{Run{}};
    for (const ElementIdentifier run_id : runs_of(paragraph_id)) {
      Run run{run_id,
              run_id == null_element_id ? std::string() : text_content(run_id)};
      if (run_id == null_element_id || !run.text.empty()) {
        runs.push_back(std::move(run));
      }
    }
    runs.emplace_back();

    // several spaces in one text node are the layout of the file
    const auto is_blank = [](const char c) {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    const auto is_plain = [](const pugi::xml_node node) {
      return node.type() == pugi::node_pcdata;
    };
    for (std::size_t i = 1; i + 1 < runs.size(); ++i) {
      const auto &[run_id, text] = runs[i];
      if (run_id == null_element_id) {
        continue;
      }
      const Run &previous = runs[i - 1];
      const bool leading =
          text.front() == ' ' && is_plain(get_node(run_id)) &&
          (text.size() == 1 || !is_blank(text[1])) &&
          (previous.id == null_element_id || previous.text.back() == ' ');
      const bool trailing =
          text.back() == ' ' &&
          is_plain(m_registry->text_element_at(run_id).last) &&
          (text.size() == 1 || !is_blank(text[text.size() - 2])) &&
          runs[i + 1].id == null_element_id;
      if (leading || trailing) {
        rewrite_run(run_id, text);
      }
    }
  }

  [[nodiscard]] ElementIdentifier
  text_insert(const ElementIdentifier element_id, const Placement where,
              const std::string &text) override {
    const ElementRegistry::Text &anchor =
        m_registry->text_element_at(element_id);
    pugi::xml_node parent = get_node(element_id).parent();
    // a run beside this one in the same parent carries the same style
    const pugi::xml_node before = where == Placement::after
                                      ? anchor.last.next_sibling()
                                      : get_node(element_id);

    const NodeSpan span = write_text_nodes(parent, before, text);
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, new_id);
    } else {
      m_registry->insert_sibling_before(element_id, new_id);
    }
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  text_insert_line_break(const ElementIdentifier element_id,
                         const Placement where) override {
    const ElementIdentifier new_id =
        TreeEditor(*m_registry)
            .insert_beside(element_id, where, "text:line-break",
                           ElementType::line_break);
    keep_spaces(paragraph_of(new_id));
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_line_break(const ElementIdentifier element_id) override {
    const auto &[new_id, unused] = m_registry->create_element(
        ElementType::line_break,
        get_node(element_id).append_child("text:line-break"));
    m_registry->append_child(element_id, new_id);
    keep_spaces(paragraph_of(new_id));
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  text_insert_image(const ElementIdentifier element_id, const Placement where,
                    const abstract::NewImage &image) override {
    pugi::xml_node parent = get_node(element_id).parent();
    const pugi::xml_node frame =
        where == Placement::after
            ? parent.insert_child_after(
                  "draw:frame", m_registry->text_element_at(element_id).last)
            : parent.insert_child_before("draw:frame", get_node(element_id));
    const ElementIdentifier frame_id = write_character_picture_(frame, image);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, frame_id);
    } else {
      m_registry->insert_sibling_before(element_id, frame_id);
    }
    keep_spaces(paragraph_of(frame_id));
    return frame_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_image(const ElementIdentifier element_id,
                       const abstract::NewImage &image) override {
    const ElementIdentifier frame_id = write_character_picture_(
        get_node(element_id).append_child("draw:frame"), image);
    m_registry->append_child(element_id, frame_id);
    keep_spaces(paragraph_of(frame_id));
    return frame_id;
  }

  [[nodiscard]] ElementIdentifier
  text_insert_annotation(const ElementIdentifier element_id,
                         const Placement where,
                         const abstract::NewAnnotation &annotation) override {
    pugi::xml_node parent = get_node(element_id).parent();
    const pugi::xml_node node =
        where == Placement::after
            ? parent.insert_child_after(
                  "office:annotation",
                  m_registry->text_element_at(element_id).last)
            : parent.insert_child_before("office:annotation",
                                         get_node(element_id));
    const ElementIdentifier annotation_id = write_annotation_(node, annotation);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, annotation_id);
    } else {
      m_registry->insert_sibling_before(element_id, annotation_id);
    }
    keep_spaces(paragraph_of(annotation_id));
    return annotation_id;
  }

  [[nodiscard]] ElementIdentifier element_append_annotation(
      const ElementIdentifier element_id,
      const abstract::NewAnnotation &annotation) override {
    const ElementIdentifier annotation_id = write_annotation_(
        get_node(element_id).append_child("office:annotation"), annotation);
    m_registry->append_child(element_id, annotation_id);
    keep_spaces(paragraph_of(annotation_id));
    return annotation_id;
  }

  /// Fills @p node as a comment and parses it; refuses, taking it out, where
  /// the text it sits in is no place for one.
  [[nodiscard]] ElementIdentifier
  write_annotation_(pugi::xml_node node,
                    const abstract::NewAnnotation &annotation) {
    if (!annotation.author.empty()) {
      node.append_child("dc:creator").text().set(annotation.author.c_str());
    }
    if (!annotation.date.empty()) {
      node.append_child("dc:date").text().set(annotation.date.c_str());
    }
    pugi::xml_node paragraph = node.append_child("text:p");
    if (!annotation.text.empty()) {
      write_text_nodes(paragraph, {}, annotation.text);
    }
    const ElementIdentifier annotation_id = parse_tree(*m_registry, node);
    if (annotation_id == null_element_id) {
      node.parent().remove_child(node);
      throw UnsupportedOperation();
    }
    pugi::xml_node root = node;
    while (root.parent().type() == pugi::node_element) {
      root = root.parent();
    }
    if (!root.attribute("xmlns:dc")) {
      root.append_attribute("xmlns:dc")
          .set_value("http://purl.org/dc/elements/1.1/");
    }
    return annotation_id;
  }

  /// Fills @p frame as a picture anchored as a character, and parses it.
  [[nodiscard]] ElementIdentifier
  write_character_picture_(pugi::xml_node frame,
                           const abstract::NewImage &image) {
    frame.append_attribute("text:anchor-type").set_value("as-char");
    m_document->write_picture(frame, image);
    return parse_tree(*m_registry, frame);
  }

  [[nodiscard]] std::vector<ElementIdentifier>
  presentation_slide_layouts() const override {
    return m_document->slide_layouts();
  }
  [[nodiscard]] std::optional<std::uint32_t>
  presentation_usual_slide_layout() const override {
    return m_document->usual_slide_layout();
  }
  [[nodiscard]] ElementIdentifier
  presentation_text_box_layout() const override {
    return m_document->text_box_layout();
  }
  [[nodiscard]] ElementIdentifier drawing_text_box_layout() const override {
    return m_document->text_box_layout();
  }

  /// A `draw:page` on the master of the slide before it, else the first
  /// master, holding a frame with one empty paragraph per text placeholder.
  /// A built-in layout the file lacks is written into `office:styles`.
  [[nodiscard]] ElementIdentifier
  presentation_insert_slide(const std::uint32_t index,
                            const std::uint32_t layout_index) override {
    const ElementIdentifier element_id = m_document->root_element();
    pugi::xml_node presentation = get_node(element_id);
    pugi::xml_node styles = m_document->styles_root().child("office:styles");
    if (!styles) {
      throw UnsupportedOperation();
    }

    std::vector<ElementIdentifier> slides;
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = element_next_sibling(id)) {
      if (element_type(id) == ElementType::slide) {
        slides.push_back(id);
      }
    }

    ElementIdentifier master_id = null_element_id;
    if (!slides.empty()) {
      master_id = slide_master_page(slides[index == 0 ? 0 : index - 1]);
    }
    if (master_id == null_element_id) {
      master_id = m_document->style_registry().first_master_page();
    }
    if (master_id == null_element_id) {
      throw UnsupportedOperation();
    }
    const std::string master =
        get_node(master_id).attribute("style:name").value();

    const auto [width, height] = page_size(*this, master_id);
    const pugi::xml_node layout =
        m_document->slide_layout_node(layout_index, width, height);

    pugi::xml_node page;
    if (index < slides.size()) {
      page = presentation.insert_child_before("draw:page",
                                              get_node(slides[index]));
    } else if (!slides.empty()) {
      page =
          presentation.insert_child_after("draw:page", get_node(slides.back()));
    } else {
      page = presentation.prepend_child("draw:page");
    }
    std::string name;
    for (std::uint32_t number = 1;; ++number) {
      name = "page" + std::to_string(number);
      if (!presentation.find_child_by_attribute("draw:page", "draw:name",
                                                name.c_str())) {
        break;
      }
    }
    write_slide(page, name, master, layout, styles);

    const ElementIdentifier slide_id = parse_slide_tree(*m_registry, page);
    if (index < slides.size()) {
      m_registry->insert_sibling_before(slides[index], slide_id);
    } else {
      m_registry->append_child(element_id, slide_id);
    }
    return slide_id;
  }

  [[nodiscard]] ElementIdentifier
  presentation_insert_text_box(const ElementIdentifier slide, const Measure &x,
                               const Measure &y, const Measure &width,
                               const Measure &height) override {
    return insert_text_box_(slide, x, y, width, height);
  }
  [[nodiscard]] ElementIdentifier
  drawing_insert_text_box(const ElementIdentifier page, const Measure &x,
                          const Measure &y, const Measure &width,
                          const Measure &height) override {
    return insert_text_box_(page, x, y, width, height);
  }
  [[nodiscard]] ElementIdentifier
  presentation_insert_image(const ElementIdentifier slide, const Measure &x,
                            const Measure &y,
                            const abstract::NewImage &image) override {
    return insert_page_shape_(slide, "draw:frame", [&](pugi::xml_node frame) {
      frame.append_attribute("draw:layer").set_value("layout");
      frame.append_attribute("svg:x").set_value(length_string(x).c_str());
      frame.append_attribute("svg:y").set_value(length_string(y).c_str());
      m_document->write_picture(frame, image);
    });
  }
  [[nodiscard]] ElementIdentifier
  drawing_insert_image(const ElementIdentifier page, const Measure &x,
                       const Measure &y,
                       const abstract::NewImage &image) override {
    return presentation_insert_image(page, x, y, image);
  }
  [[nodiscard]] ElementIdentifier
  presentation_insert_stroke(const ElementIdentifier slide,
                             const abstract::NewStroke &stroke) override {
    return insert_page_shape_(slide, "draw:path", [&](pugi::xml_node path) {
      write_stroke(
          path,
          m_document->style_registry().create_stroke_style(
              automatic_styles_of(path.parent()), stroke.color, stroke.width),
          stroke);
      path.append_attribute("draw:layer").set_value("layout");
    });
  }
  [[nodiscard]] ElementIdentifier
  drawing_insert_stroke(const ElementIdentifier page,
                        const abstract::NewStroke &stroke) override {
    return presentation_insert_stroke(page, stroke);
  }

  /// Anchored to the sheet, in its `table:shapes` (ODF 1.3 part 3, 9.2.8).
  [[nodiscard]] ElementIdentifier
  spreadsheet_insert_stroke(const ElementIdentifier sheet,
                            const abstract::NewStroke &stroke) override {
    pugi::xml_node table = get_node(sheet);
    pugi::xml_node shapes = table.child("table:shapes");
    if (!shapes) {
      static constexpr std::array<std::string_view, 6> before = {
          "table:title",       "table:desc",     "table:table-source",
          "office:dde-source", "table:scenario", "office:forms"};
      pugi::xml_node next = table.first_child();
      while (std::ranges::contains(before, std::string_view(next.name()))) {
        next = next.next_sibling();
      }
      shapes = next ? table.insert_child_before("table:shapes", next)
                    : table.append_child("table:shapes");
    }
    pugi::xml_node path = shapes.append_child("draw:path");
    write_stroke(path,
                 m_document->style_registry().create_stroke_style(
                     automatic_styles_of(path), stroke.color, stroke.width),
                 stroke);
    const ElementIdentifier frame = parse_tree(*m_registry, path);
    m_registry->append_child(sheet, frame);
    return frame;
  }

  /// A `draw:frame` holding a `draw:text-box` with one empty paragraph.
  [[nodiscard]] ElementIdentifier
  insert_text_box_(const ElementIdentifier element_id, const Measure &x,
                   const Measure &y, const Measure &width,
                   const Measure &height) {
    return insert_page_shape_(
        element_id, "draw:frame", [&](pugi::xml_node frame) {
          write_text_box(frame,
                         m_document->style_registry().create_text_box_style(
                             automatic_styles_of(frame.parent())),
                         x, y, width, height);
        });
  }

  /// A @p tag that @p fill writes, ahead of the slide's notes, which
  /// LibreOffice keeps last.
  [[nodiscard]] ElementIdentifier
  insert_page_shape_(const ElementIdentifier element_id, const char *tag,
                     const std::function<void(pugi::xml_node)> &fill) {
    if (const ElementType type = element_type(element_id);
        type != ElementType::slide && type != ElementType::page) {
      throw UnsupportedOperation();
    }
    pugi::xml_node page = get_node(element_id);
    const pugi::xml_node notes = page.child("presentation:notes");
    pugi::xml_node frame =
        notes ? page.insert_child_before(tag, notes) : page.append_child(tag);
    fill(frame);

    const ElementIdentifier frame_id = parse_tree(*m_registry, frame);
    // what the notes hold is parsed into the slide too, after its shapes
    ElementIdentifier before = null_element_id;
    for (ElementIdentifier id = element_first_child(element_id);
         notes && id != null_element_id; id = element_next_sibling(id)) {
      if (get_node(id).parent() == notes) {
        before = id;
        break;
      }
    }
    if (before != null_element_id) {
      m_registry->insert_sibling_before(before, frame_id);
    } else {
      m_registry->append_child(element_id, frame_id);
    }
    return frame_id;
  }

  [[nodiscard]] std::vector<ElementIdentifier>
  spreadsheet_kept_sheets() const override {
    return {};
  }

  /// A `table:table` with one column and one row, as a new document has
  /// (ODF 1.3 part 3, 9.1.2), before the sheet at @p index or after the last.
  [[nodiscard]] ElementIdentifier
  spreadsheet_insert_sheet(const std::uint32_t index,
                           const std::string &name) override {
    const ElementIdentifier element_id = m_document->root_element();
    pugi::xml_node spreadsheet = get_node(element_id);
    const std::vector<ElementIdentifier> sheets = sheets_();

    pugi::xml_node node;
    if (index < sheets.size()) {
      node = spreadsheet.insert_child_before("table:table",
                                             get_node(sheets[index]));
    } else if (!sheets.empty()) {
      node = spreadsheet.insert_child_after("table:table",
                                            get_node(sheets.back()));
    } else {
      node = spreadsheet.prepend_child("table:table");
    }
    node.append_attribute("table:name").set_value(name.c_str());
    node.append_child("table:table-column");
    node.append_child("table:table-row").append_child("table:table-cell");

    const ElementIdentifier sheet_id = parse_sheet_tree(*m_registry, node);
    if (index < sheets.size()) {
      m_registry->insert_sibling_before(sheets[index], sheet_id);
    } else {
      m_registry->append_child(element_id, sheet_id);
    }

    // a formula naming the sheet resolves now, and a sheet range may span it
    m_edits.note_moved();
    return sheet_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_text(const ElementIdentifier element_id,
                      const std::string &text) override {
    pugi::xml_node node = get_node(element_id);
    const NodeSpan span = write_text_nodes(node, {}, text);
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    m_registry->append_child(element_id, new_id);
    return new_id;
  }

  /// Nothing else changes with it, so a restore brings back all it took: a
  /// reference to a removed sheet reads `#REF!` meanwhile, and a custom show
  /// keeps naming a removed slide, which LibreOffice passes over.
  void element_remove(const ElementIdentifier element_id) override {
    const bool sheet = element_type(element_id) == ElementType::sheet;
    const ElementIdentifier paragraph_id = paragraph_of(element_id);
    TreeEditor(*m_registry).remove(element_id);
    keep_spaces(paragraph_id);
    if (sheet) {
      m_edits.note_moved();
    }
  }

  ElementIdentifier
  element_restore(const ElementIdentifier element_id) override {
    const ElementIdentifier restored_id =
        TreeEditor(*m_registry).restore(element_id);
    if (element_type(restored_id) == ElementType::sheet) {
      const std::string name = sheet_name(restored_id);
      for (ElementIdentifier id =
               element_first_child(element_parent(restored_id));
           id != null_element_id; id = element_next_sibling(id)) {
        if (id != restored_id && element_type(id) == ElementType::sheet &&
            util::string::equals_ignore_case(sheet_name(id), name)) {
          TreeEditor(*m_registry).remove(restored_id);
          throw std::invalid_argument("a sheet is named " + name + " by now");
        }
      }
      m_edits.note_moved();
    }
    keep_spaces(paragraph_of(restored_id));
    return restored_id;
  }

  void spreadsheet_move_sheet(const ElementIdentifier sheet,
                              const std::uint32_t index) override {
    move_(sheet, index);
  }
  void presentation_move_slide(const ElementIdentifier slide,
                               const std::uint32_t index) override {
    move_(slide, index);
  }

  /// The node and the element move together, before the one now at
  /// @p index, else after the last.
  void move_(const ElementIdentifier element_id, const std::uint32_t index) {
    const ElementType type = element_type(element_id);
    const ElementIdentifier parent_id = element_parent(element_id);
    std::vector<ElementIdentifier> others;
    for (ElementIdentifier id = element_first_child(parent_id);
         id != null_element_id; id = element_next_sibling(id)) {
      if (id != element_id && element_type(id) == type) {
        others.push_back(id);
      }
    }
    if (others.empty()) {
      return;
    }
    const pugi::xml_node node = get_node(element_id);
    pugi::xml_node parent = node.parent();
    m_registry->unlink_child(element_id);
    if (index < others.size()) {
      parent.insert_move_before(node, get_node(others[index]));
      m_registry->insert_sibling_before(others[index], element_id);
    } else {
      parent.insert_move_after(node, get_node(others.back()));
      m_registry->insert_sibling_after(others.back(), element_id);
    }
    if (type == ElementType::sheet) {
      m_edits.note_moved();
    }
  }
  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  /// Cuts the span around the run and copies its style, or wraps a bare run
  /// in a new span carrying the delta alone.
  void text_set_style(const ElementIdentifier element_id,
                      const TextStyle &style) override {
    const ElementIdentifier parent_id = element_parent(element_id);
    ElementIdentifier span_id = null_element_id;
    const char *base_name = nullptr;
    if (parent_id != null_element_id &&
        element_type(parent_id) == ElementType::span) {
      span_id = TreeEditor(*m_registry).isolate(element_id);
      base_name = get_node(span_id).attribute("text:style-name").value();
    } else {
      span_id = wrap_in_span(element_id);
    }

    pugi::xml_node span_node = get_node(span_id);
    const std::string name = m_document->style_registry().create_text_style(
        automatic_styles_of(span_node), base_name, style, is_in_link(span_id));
    pugi::xml_attribute attribute = span_node.attribute("text:style-name");
    if (!attribute) {
      attribute = span_node.prepend_attribute("text:style-name");
    }
    attribute.set_value(name.c_str());
  }

  [[nodiscard]] std::string
  link_href(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("xlink:href").value();
  }

  [[nodiscard]] std::string
  bookmark_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("text:name").value();
  }

  [[nodiscard]] std::optional<std::string>
  annotation_author(const ElementIdentifier element_id) const override {
    return child_text_(element_id, "dc:creator");
  }
  [[nodiscard]] std::optional<std::string>
  annotation_date(const ElementIdentifier element_id) const override {
    return child_text_(element_id, "dc:date");
  }

  [[nodiscard]] std::optional<std::string>
  child_text_(const ElementIdentifier element_id, const char *name) const {
    if (const pugi::xml_node child = get_node(element_id).child(name)) {
      return child.text().get();
    }
    return std::nullopt;
  }

  [[nodiscard]] ListType
  list_type(const ElementIdentifier element_id) const override {
    return m_registry->list_type(element_id);
  }

  [[nodiscard]] std::optional<ListDefinition>
  list_definition(const ElementIdentifier element_id) const override {
    return odf::list_definition(*m_registry, m_document->style_registry(),
                                element_id);
  }

  [[nodiscard]] TextStyle
  list_item_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] std::string
  list_item_marker(const ElementIdentifier element_id) const override {
    return m_registry->list_marker(element_id).text;
  }

  [[nodiscard]] std::optional<std::uint32_t>
  list_item_number(const ElementIdentifier element_id) const override {
    return m_registry->list_marker(element_id).number;
  }

  [[nodiscard]] std::optional<ListCount>
  list_item_count(const ElementIdentifier element_id) const override {
    return m_registry->list_marker(element_id).count;
  }

  [[nodiscard]] TableDimensions
  table_dimensions(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);

    TableDimensions result;
    TableCursor cursor;

    for_each_table_column(node, [&](const pugi::xml_node column) {
      const auto columns_repeated =
          column.attribute("table:number-columns-repeated").as_uint(1);
      cursor.add_column(columns_repeated);
    });

    result.columns = cursor.column();
    cursor = {};

    for_each_table_row(node, [&](const pugi::xml_node row) {
      const auto rows_repeated =
          row.attribute("table:number-rows-repeated").as_uint(1);
      cursor.add_row(rows_repeated);
    });

    result.rows = cursor.row();

    return result;
  }
  [[nodiscard]] ElementIdentifier
  table_first_column(const ElementIdentifier element_id) const override {
    return m_registry->table_element_at(element_id).first_column_id;
  }
  [[nodiscard]] ElementIdentifier
  table_first_row(const ElementIdentifier element_id) const override {
    return element_first_child(element_id);
  }
  [[nodiscard]] TableStyle
  table_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_style;
  }

  void table_insert_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    TableGrid grid = table_grid_(element_id);
    const std::uint32_t rows = grid.rows.size();
    const std::uint32_t template_row = row < rows ? row : rows - 1;
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);

    std::vector<pugi::xml_node> grown;
    const pugi::xml_node like = grid.rows[template_row];
    pugi::xml_node last = grid.rows.back();
    for (std::uint32_t k = 0; k < count; ++k) {
      pugi::xml_node node =
          row < rows
              ? like.parent().insert_child_before("table:table-row",
                                                  grid.rows[row])
              : last.parent().insert_child_after("table:table-row", last);
      last = node;
      copy_style_name_(like, node);
      for (std::uint32_t column = 0; column < grid.columns; ++column) {
        const Owner &owner = grid.owners[template_row][column];
        const pugi::xml_node owner_node = grid.cells[owner.row][owner.column];
        if (owner.row < row && owner.row + spanned_(owner_node, true) > row) {
          if (k == 0 && owner.column == column) {
            grown.push_back(owner_node);
          }
          node.append_child("table:covered-table-cell");
        } else if (owner.row == template_row && owner.column < column) {
          node.append_child("table:covered-table-cell");
        } else {
          write_cell_(node.append_child("table:table-cell"), owner_node,
                      owner.row == template_row ? spanned_(owner_node, false)
                                                : 1);
        }
      }
      const ElementIdentifier new_id = parse_tree(*m_registry, node);
      if (row < rows) {
        m_registry->insert_sibling_before(row_ids[row], new_id);
      } else {
        m_registry->append_child(element_id, new_id);
      }
    }
    for (pugi::xml_node owner : grown) {
      set_spanned_(owner, true, spanned_(owner, true) + count);
    }
  }

  void table_delete_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    TableGrid grid = table_grid_(element_id);
    const std::vector<std::pair<pugi::xml_node, std::uint32_t>> shrunk =
        shrunk_spans_(grid, row, count, true);
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    for (const auto &[owner, span] : shrunk) {
      set_spanned_(owner, true, span);
    }
    for (std::uint32_t r = row; r < row + count; ++r) {
      xml::TreeEditor(*m_registry).discard(row_ids[r]);
    }
  }

  void table_insert_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    TableGrid grid = table_grid_(element_id);
    const std::uint32_t template_column =
        column < grid.columns ? column : grid.columns - 1;
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);

    std::vector<pugi::xml_node> grown;
    for (std::uint32_t r = 0; r < grid.rows.size(); ++r) {
      const Owner &owner = grid.owners[r][template_column];
      const pugi::xml_node owner_node = grid.cells[owner.row][owner.column];
      const bool grows = owner.column < column &&
                         owner.column + spanned_(owner_node, false) > column;
      if (grows && owner.row == r) {
        grown.push_back(owner_node);
      }
      const std::vector<ElementIdentifier> cell_ids = children_of_(row_ids[r]);
      for (std::uint32_t k = 0; k < count; ++k) {
        pugi::xml_node node =
            column < grid.columns
                ? grid.rows[r].insert_child_before(
                      grows ? "table:covered-table-cell" : "table:table-cell",
                      grid.cells[r][column])
                : grid.rows[r].append_child("table:table-cell");
        if (!grows) {
          write_cell_(node, owner_node, 1);
        }
        const ElementIdentifier new_id = parse_tree(*m_registry, node);
        if (column < grid.columns) {
          m_registry->insert_sibling_before(cell_ids[column], new_id);
        } else {
          m_registry->append_child(row_ids[r], new_id);
        }
      }
    }
    for (pugi::xml_node owner : grown) {
      set_spanned_(owner, false, spanned_(owner, false) + count);
    }
    // the new columns take the width of the one they copy
    pugi::xml_node definition = column_definition_(element_id, template_column);
    xml::set_attribute(
        definition, "table:number-columns-repeated",
        std::to_string(
            definition.attribute("table:number-columns-repeated").as_uint(1) +
            count)
            .c_str());
    relink_columns_(element_id, column, count, true);
  }

  void table_delete_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    TableGrid grid = table_grid_(element_id);
    const std::vector<std::pair<pugi::xml_node, std::uint32_t>> shrunk =
        shrunk_spans_(grid, column, count, false);
    std::vector<pugi::xml_node> definitions;
    for (std::uint32_t c = column; c < column + count; ++c) {
      definitions.push_back(column_definition_(element_id, c));
    }
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    for (const auto &[owner, span] : shrunk) {
      set_spanned_(owner, false, span);
    }
    for (std::uint32_t r = 0; r < grid.rows.size(); ++r) {
      const std::vector<ElementIdentifier> cell_ids = children_of_(row_ids[r]);
      for (std::uint32_t c = column; c < column + count; ++c) {
        xml::TreeEditor(*m_registry).discard(cell_ids[c]);
      }
    }
    for (pugi::xml_node definition : definitions) {
      const std::uint32_t repeated =
          definition.attribute("table:number-columns-repeated").as_uint(1);
      if (repeated > 1) {
        xml::set_attribute(definition, "table:number-columns-repeated",
                           std::to_string(repeated - 1).c_str());
      } else {
        definition.parent().remove_child(definition);
      }
    }
    relink_columns_(element_id, column, count, false);
  }

  /// The cell whose span covers a grid position.
  struct Owner final {
    std::uint32_t row{0};
    std::uint32_t column{0};
  };
  /// A text table's rows, a node per grid position in each, covered cells
  /// included, and the owner of each position.
  struct TableGrid final {
    std::vector<pugi::xml_node> rows;
    std::vector<std::vector<pugi::xml_node>> cells;
    std::vector<std::vector<Owner>> owners;
    std::uint32_t columns{0};
  };

  /// @throws UnsupportedOperation for a repeated row or cell, or a row that
  /// fills a grid of another width.
  [[nodiscard]] TableGrid
  table_grid_(const ElementIdentifier element_id) const {
    TableGrid grid;
    grid.columns = table_dimensions(element_id).columns;
    for_each_table_row(get_node(element_id), [&](const pugi::xml_node row) {
      if (row.attribute("table:number-rows-repeated").as_uint(1) > 1) {
        throw UnsupportedOperation();
      }
      std::vector<pugi::xml_node> &cells = grid.cells.emplace_back();
      for (const pugi::xml_node cell : row.children()) {
        const std::string_view name = cell.name();
        if (name != "table:table-cell" && name != "table:covered-table-cell") {
          continue;
        }
        if (cell.attribute("table:number-columns-repeated").as_uint(1) > 1) {
          throw UnsupportedOperation();
        }
        cells.push_back(cell);
      }
      if (cells.size() != grid.columns) {
        throw UnsupportedOperation();
      }
      grid.rows.push_back(row);
    });
    const std::uint32_t rows = grid.rows.size();
    grid.owners.assign(rows, std::vector<Owner>(grid.columns));
    for (std::uint32_t r = 0; r < rows; ++r) {
      for (std::uint32_t c = 0; c < grid.columns; ++c) {
        if (std::string_view(grid.cells[r][c].name()) != "table:table-cell") {
          continue;
        }
        const std::uint32_t bottom =
            std::min(rows, r + spanned_(grid.cells[r][c], true));
        const std::uint32_t right =
            std::min(grid.columns, c + spanned_(grid.cells[r][c], false));
        for (std::uint32_t rr = r; rr < bottom; ++rr) {
          for (std::uint32_t cc = c; cc < right; ++cc) {
            grid.owners[rr][cc] = {r, c};
          }
        }
      }
    }
    return grid;
  }

  /// The rows or columns a cell spans.
  [[nodiscard]] static std::uint32_t spanned_(const pugi::xml_node cell,
                                              const bool rows) {
    return cell
        .attribute(rows ? "table:number-rows-spanned"
                        : "table:number-columns-spanned")
        .as_uint(1);
  }
  static void set_spanned_(pugi::xml_node cell, const bool rows,
                           const std::uint32_t span) {
    const char *name =
        rows ? "table:number-rows-spanned" : "table:number-columns-spanned";
    if (span > 1) {
      xml::set_attribute(cell, name, std::to_string(span).c_str());
    } else {
      cell.remove_attribute(name);
    }
  }

  /// The spans the removal of @p count rows or columns from @p at shrinks,
  /// each with its new size.
  /// @throws UnsupportedOperation where a span starts among them and reaches
  /// past them.
  [[nodiscard]] static std::vector<std::pair<pugi::xml_node, std::uint32_t>>
  shrunk_spans_(const TableGrid &grid, const std::uint32_t at,
                const std::uint32_t count, const bool rows) {
    std::vector<std::pair<pugi::xml_node, std::uint32_t>> result;
    for (std::uint32_t r = 0; r < grid.rows.size(); ++r) {
      for (std::uint32_t c = 0; c < grid.columns; ++c) {
        const pugi::xml_node cell = grid.cells[r][c];
        if (std::string_view(cell.name()) != "table:table-cell") {
          continue;
        }
        const std::uint32_t start = rows ? r : c;
        const std::uint32_t end = start + spanned_(cell, rows);
        if (start < at && end > at) {
          result.emplace_back(cell, spanned_(cell, rows) -
                                        (std::min(end, at + count) - at));
        } else if (start >= at && start < at + count && end > at + count) {
          throw UnsupportedOperation();
        }
      }
    }
    return result;
  }

  /// The children of @p element_id, in order.
  [[nodiscard]] std::vector<ElementIdentifier>
  children_of_(const ElementIdentifier element_id) const {
    std::vector<ElementIdentifier> result;
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = element_next_sibling(id)) {
      result.push_back(id);
    }
    return result;
  }

  static void copy_style_name_(const pugi::xml_node from, pugi::xml_node to) {
    if (const pugi::xml_attribute style = from.attribute("table:style-name")) {
      to.append_attribute("table:style-name").set_value(style.value());
    }
  }

  /// Fills @p cell as an empty one in the style of @p like, spanning
  /// @p columns.
  static void write_cell_(pugi::xml_node cell, const pugi::xml_node like,
                          const std::uint32_t columns) {
    copy_style_name_(like, cell);
    if (columns > 1) {
      cell.append_attribute("table:number-columns-spanned").set_value(columns);
    }
    cell.append_attribute("office:value-type").set_value("string");
    pugi::xml_node paragraph = cell.append_child("text:p");
    if (const pugi::xml_attribute style =
            like.child("text:p").attribute("text:style-name")) {
      paragraph.append_attribute("text:style-name").set_value(style.value());
    }
  }

  /// The `table:table-column` that defines grid column @p column.
  [[nodiscard]] pugi::xml_node
  column_definition_(const ElementIdentifier element_id,
                     const std::uint32_t column) const {
    pugi::xml_node result;
    std::uint32_t at = 0;
    for_each_table_column(get_node(element_id), [&](const pugi::xml_node node) {
      const std::uint32_t repeated =
          node.attribute("table:number-columns-repeated").as_uint(1);
      if (!result && column < at + repeated) {
        result = node;
      }
      at += repeated;
    });
    if (!result) {
      throw UnsupportedOperation();
    }
    return result;
  }

  /// Relinks the columns after an edit, preserving the surviving ids.
  void relink_columns_(const ElementIdentifier element_id,
                       const std::uint32_t at, const std::uint32_t count,
                       const bool insert) {
    std::vector<pugi::xml_node> columns;
    for_each_table_column(get_node(element_id), [&](const pugi::xml_node node) {
      const std::uint32_t repeated =
          node.attribute("table:number-columns-repeated").as_uint(1);
      for (std::uint32_t i = 0; i < repeated; ++i) {
        columns.push_back(node);
      }
    });
    xml::TreeEditor(*m_registry)
        .relink_columns(element_id, columns, at, count, insert);
  }

  [[nodiscard]] TableColumnStyle
  table_column_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_column_style;
  }

  [[nodiscard]] TableRowStyle
  table_row_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_row_style;
  }

  [[nodiscard]] bool
  table_cell_is_covered(const ElementIdentifier element_id) const override {
    return std::strcmp(get_node(element_id).name(),
                       "table:covered-table-cell") == 0;
  }
  [[nodiscard]] TableDimensions
  table_cell_span(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return {node.attribute("table:number-rows-spanned").as_uint(1),
            node.attribute("table:number-columns-spanned").as_uint(1)};
  }
  [[nodiscard]] ValueType
  table_cell_value_type(const ElementIdentifier element_id) const override {
    return value_type_of(get_node(element_id));
  }
  [[nodiscard]] TableCellStyle
  table_cell_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_cell_style;
  }

  [[nodiscard]] ShapeType
  frame_shape_type(const ElementIdentifier element_id) const override {
    return m_registry->shape_type(element_id);
  }
  [[nodiscard]] AnchorType
  frame_anchor_type(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);

    const char *anchor_type = node.attribute("text:anchor-type").value();
    if (std::strcmp("as-char", anchor_type) == 0) {
      return AnchorType::as_char;
    }
    if (std::strcmp("char", anchor_type) == 0) {
      return AnchorType::at_char;
    }
    if (std::strcmp("paragraph", anchor_type) == 0) {
      return AnchorType::at_paragraph;
    }
    if (std::strcmp("page", anchor_type) == 0) {
      return AnchorType::at_page;
    }
    return AnchorType::at_page;
  }
  [[nodiscard]] std::optional<Measure>
  frame_x(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const std::optional<Measure> measure =
            read_measure(node.attribute("svg:x"));
        measure.has_value()) {
      const double hang = content_hang_cm_(element_id);
      return hang == 0 || measure->unit().dimension() != Dimension::length
                 ? measure
                 : Measure(measure->magnitude_in(KnownUnit::centimetre) - hang,
                           DynamicUnit("cm"));
    }
    if (const std::optional<DrawingPath> box = connector_box(node);
        box.has_value()) {
      return hundredth_millimetres(box->x);
    }
    return {};
  }
  [[nodiscard]] std::optional<Measure>
  frame_y(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const std::optional<Measure> measure =
            read_measure(node.attribute("svg:y"));
        measure.has_value()) {
      return measure;
    }
    if (const std::optional<DrawingPath> box = connector_box(node);
        box.has_value()) {
      return hundredth_millimetres(box->y);
    }
    return {};
  }
  [[nodiscard]] std::optional<Measure>
  frame_width(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const std::optional<Measure> measure =
            read_measure(node.attribute("svg:width"));
        measure.has_value()) {
      return measure;
    }
    if (const std::optional<DrawingPath> box = connector_box(node);
        box.has_value()) {
      return hundredth_millimetres(box->width);
    }
    return {};
  }
  [[nodiscard]] std::optional<Measure>
  frame_height(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const std::optional<Measure> measure =
            read_measure(node.attribute("svg:height"));
        measure.has_value()) {
      return measure;
    }
    if (const std::optional<DrawingPath> box = connector_box(node);
        box.has_value()) {
      return hundredth_millimetres(box->height);
    }
    return {};
  }
  /// A line or a connector states its ends, not a box; a rotated frame
  /// places itself with `draw:transform`.
  void frame_move_to(const ElementIdentifier element_id, const Measure &x,
                     const Measure &y) override {
    pugi::xml_node node = get_node(element_id);
    if (!node.attribute("svg:width") || node.attribute("draw:transform") ||
        frame_anchor_type(element_id) == AnchorType::as_char) {
      throw UnsupportedOperation();
    }
    const double hang = content_hang_cm_(element_id);
    xml::set_attribute(
        node, "svg:x",
        length_string(
            hang == 0 ? x
                      : Measure(x.magnitude_in(KnownUnit::centimetre) + hang,
                                DynamicUnit("cm")))
            .c_str());
    xml::set_attribute(node, "svg:y", length_string(y).c_str());
  }
  void frame_resize(const ElementIdentifier element_id, const Measure &width,
                    const Measure &height) override {
    pugi::xml_node node = get_node(element_id);
    if (!node.attribute("svg:width")) {
      throw UnsupportedOperation();
    }
    xml::set_attribute(node, "svg:width", length_string(width).c_str());
    xml::set_attribute(node, "svg:height", length_string(height).c_str());
  }
  [[nodiscard]] std::optional<std::int32_t>
  frame_z_index(const ElementIdentifier element_id) const override {
    const pugi::xml_attribute attribute =
        get_node(element_id).attribute("draw:z-index");
    if (!attribute) {
      return std::nullopt;
    }
    return static_cast<std::int32_t>(attribute.as_int());
  }
  [[nodiscard]] std::optional<DrawingTransform>
  frame_transform(const ElementIdentifier element_id) const override {
    return read_transform(get_node(element_id));
  }
  [[nodiscard]] std::optional<DrawingPath>
  frame_path(const ElementIdentifier element_id) const override {
    if (m_registry->shape_type(element_id) != ShapeType::custom) {
      return {};
    }
    return read_path(get_node(element_id));
  }
  [[nodiscard]] std::optional<TextPathMode>
  frame_text_path(const ElementIdentifier element_id) const override {
    if (m_registry->shape_type(element_id) != ShapeType::custom) {
      return {};
    }
    const pugi::xml_node geometry =
        get_node(element_id).child("draw:enhanced-geometry");
    if (!geometry.attribute("draw:text-path").as_bool()) {
      return {};
    }
    const std::string_view mode =
        geometry.attribute("draw:text-path-mode").value();
    if (mode == "shape") {
      return TextPathMode::shape;
    }
    if (mode == "path") {
      return TextPathMode::path;
    }
    return TextPathMode::normal;
  }
  [[nodiscard]] std::optional<DrawingLine>
  frame_line(const ElementIdentifier element_id) const override {
    if (m_registry->shape_type(element_id) != ShapeType::line) {
      return {};
    }
    const pugi::xml_node node = get_node(element_id);
    return DrawingLine{
        .x1 = read_measure_or_zero(node.attribute("svg:x1")),
        .y1 = read_measure_or_zero(node.attribute("svg:y1")),
        .x2 = read_measure_or_zero(node.attribute("svg:x2")),
        .y2 = read_measure_or_zero(node.attribute("svg:y2")),
    };
  }
  [[nodiscard]] GraphicStyle
  frame_style(const ElementIdentifier element_id) const override {
    GraphicStyle result = get_intermediate_style(element_id).graphic_style;
    if (const std::optional<TextWrap> wrap =
            wrap_by_position(element_id, result)) {
      result.text_wrap = wrap;
    }
    if (std::strcmp(get_node(element_id).name(), "draw:g") == 0) {
      // LibreOffice casts no shadow from the style of a group
      result.shadow.reset();
    }
    if (shows_a_fill(element_id)) {
      result.fill_color = default_fill(element_id, result.fill_color);
    }
    return result;
  }

  /// Whether a default fill can show on @p element_id: not on a frame, nor on
  /// a shape that encloses no area.
  [[nodiscard]] bool shows_a_fill(const ElementIdentifier element_id) const {
    const ShapeType type = frame_shape_type(element_id);
    if (type == ShapeType::none || type == ShapeType::line) {
      return false;
    }
    const std::string_view name = get_node(element_id).name();
    return name != "draw:polyline" && name != "draw:connector";
  }

  /// LibreOffice's fill of a shape where no style states one: solid, and in
  /// its default color where none states a color.
  [[nodiscard]] std::optional<Color>
  default_fill(const ElementIdentifier element_id,
               std::optional<Color> fill_color) const {
    const Color fallback = default_fill_color();
    if (!states_graphic(element_id, "draw:fill")) {
      const Color color = fill_color.value_or(fallback);
      fill_color = Color(color.red, color.green, color.blue, 255);
    }
    if (fill_color.has_value() && fill_color->alpha != 0 &&
        !states_graphic(element_id, "draw:fill-color")) {
      fill_color = fallback;
    }
    return fill_color;
  }

  /// Whether a style `get_intermediate_style` takes for @p element_id, or the
  /// `graphic` default style, states the graphic property @p name.
  [[nodiscard]] bool states_graphic(const ElementIdentifier element_id,
                                    const char *name) const {
    const StyleRegistry &registry = m_document->style_registry();
    for (ElementIdentifier id = element_id; id != null_element_id;
         id = element_parent(id)) {
      if (registry.graphic_attribute(get_style_name(id), name)) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] bool
  image_is_internal(const ElementIdentifier element_id) const override {
    if (image_data(element_id)) {
      return true;
    }
    if (m_document->as_filesystem() == nullptr) {
      return false;
    }
    if (is_object(element_id)) {
      return object_file(element_id).has_value();
    }
    try {
      const AbsPath path = Path(image_href(element_id)).make_absolute();
      return m_document->as_filesystem()->is_file(path);
    } catch (...) { // NOLINT(bugprone-empty-catch): any error => not internal
    }
    return false;
  }
  [[nodiscard]] std::optional<File>
  image_file(const ElementIdentifier element_id) const override {
    if (const pugi::xml_node data = image_data(element_id)) {
      return File(std::make_shared<MemoryFile>(
          crypto::util::base64_decode(data.text().get())));
    }
    if (m_document->as_filesystem() == nullptr) {
      return std::nullopt;
    }
    if (is_object(element_id)) {
      return object_file(element_id);
    }
    const AbsPath path = Path(image_href(element_id)).make_absolute();
    return File(m_document->as_filesystem()->open(path));
  }
  [[nodiscard]] std::string
  image_href(const ElementIdentifier element_id) const override {
    // an embedded image has no path of its own, and the renderer names the
    // resource it writes after this
    if (image_data(element_id)) {
      return "image" + std::to_string(element_id);
    }
    std::string href = get_node(element_id).attribute("xlink:href").value();
    if (is_object(element_id)) {
      return replacement_href(element_id).value_or(href + "/chart.svg");
    }
    return href;
  }
  [[nodiscard]] std::optional<std::string>
  image_description(const ElementIdentifier element_id) const override {
    // LibreOffice writes its short text alternative to `svg:title` and the
    // longer description to `svg:desc`
    const pugi::xml_node frame = get_node(element_id).parent();
    const std::array<std::string_view, 2> candidates{
        frame.child("svg:title").text().get(),
        frame.child("svg:desc").text().get()};
    return first_image_description(candidates);
  }

private:
  /// A page's own fill, else its master page's unless
  /// `presentation:background-visible` turns that off ([OpenDocument] 20.232).
  [[nodiscard]] GraphicStyle
  page_like_background(const ElementIdentifier element_id,
                       const ElementIdentifier master_page_id) const {
    const StyleRegistry &styles = m_document->style_registry();
    const pugi::xml_node properties = styles.drawing_page_properties(
        get_node(element_id).attribute("draw:style-name").value());
    if (std::optional<GraphicStyle> own = drawing_page_fill(properties);
        own.has_value()) {
      return *std::move(own);
    }
    if (master_page_id == null_element_id ||
        std::strcmp(
            properties.attribute("presentation:background-visible").value(),
            "false") == 0) {
      return {};
    }
    return drawing_page_fill(
               styles.drawing_page_properties(get_node(master_page_id)
                                                  .attribute("draw:style-name")
                                                  .value()))
        .value_or(GraphicStyle());
  }

  /// What @p properties fill a page with; none where they state no fill.
  [[nodiscard]] std::optional<GraphicStyle>
  drawing_page_fill(const pugi::xml_node properties) const {
    const std::string_view fill = drawing_page_fill_kind(properties);
    if (fill == "none") {
      return std::nullopt;
    }
    const StyleRegistry &styles = m_document->style_registry();
    GraphicStyle result = styles.drawing_page_fill(properties);
    if (fill == "bitmap") {
      result.fill_bitmap =
          bitmap_fill(styles.fill_image_node(
                          properties.attribute("draw:fill-image-name").value()),
                      read_bitmap_repeat(properties.attribute("style:repeat")));
    }
    return result;
  }

  /// The image of a `draw:fill-image`: its `office:binary-data`, else the
  /// package file it names. None where neither is there.
  [[nodiscard]] std::optional<BitmapFill>
  bitmap_fill(const pugi::xml_node fill_image,
              const BitmapRepeat repeat) const {
    if (const pugi::xml_node data = fill_image.child("office:binary-data")) {
      return BitmapFill{.file = File(std::make_shared<MemoryFile>(
                            crypto::util::base64_decode(data.text().get()))),
                        .href = {},
                        .repeat = repeat};
    }
    std::string href = fill_image.attribute("xlink:href").value();
    std::optional<File> file = package_file(href);
    if (!file.has_value()) {
      return std::nullopt;
    }
    return BitmapFill{
        .file = *std::move(file), .href = std::move(href), .repeat = repeat};
  }

  /// The file at @p href in the package; none where there is no such file.
  [[nodiscard]] std::optional<File>
  package_file(const std::string_view href) const {
    if (href.empty() || m_document->as_filesystem() == nullptr) {
      return std::nullopt;
    }
    try {
      const AbsPath path = Path(href).make_absolute();
      if (m_document->as_filesystem()->is_file(path)) {
        return File(m_document->as_filesystem()->open(path));
      }
    } catch (...) { // NOLINT(bugprone-empty-catch): an unusable path is none
    }
    return std::nullopt;
  }

  /// How far the first line of the paragraph @p element_id hangs out of it.
  [[nodiscard]] double paragraph_hang_(const ElementIdentifier element_id,
                                       const KnownUnit unit) const {
    const std::optional<Measure> indent =
        paragraph_style(element_id).text_indent;
    return indent.has_value() && indent->unit().dimension() == Dimension::length
               ? std::max(-indent->magnitude_in(unit), 0.0)
               : 0;
  }

  /// @ref paragraph_hang_ where @p element_id counts from it: LibreOffice
  /// starts `paragraph-content` at the first line, the renderer at the others.
  [[nodiscard]] double
  content_hang_cm_(const ElementIdentifier element_id) const {
    return counts_from_hang_(element_id)
               ? paragraph_hang_(element_parent(element_id),
                                 KnownUnit::centimetre)
               : 0;
  }

  [[nodiscard]] bool
  counts_from_hang_(const ElementIdentifier element_id) const {
    return frame_anchor_type(element_id) == AnchorType::at_paragraph &&
           element_type(element_parent(element_id)) == ElementType::paragraph &&
           std::strcmp(m_document->style_registry()
                           .graphic_attribute(get_style_name(element_id),
                                              "style:horizontal-rel")
                           .value(),
                       "paragraph-content") == 0;
  }

  /// Keeps the drawings of the paragraph @p element_id where they are to its
  /// text, its first line having hung @p before centimetres out of it.
  void keep_drawings_(const ElementIdentifier element_id,
                      const double before) const {
    const double offset =
        paragraph_hang_(element_id, KnownUnit::centimetre) - before;
    if (offset == 0) {
      return;
    }
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = element_next_sibling(id)) {
      if (element_type(id) != ElementType::frame || !counts_from_hang_(id)) {
        continue;
      }
      pugi::xml_attribute x = get_node(id).attribute("svg:x");
      if (const std::optional<Measure> at = read_measure(x);
          at.has_value() && at->unit().dimension() == Dimension::length) {
        x.set_value(
            length_string(
                Measure(at->magnitude_in(KnownUnit::centimetre) + offset,
                        DynamicUnit("cm")))
                .c_str());
      }
    }
  }

  [[nodiscard]] std::optional<TextWrap>
  wrap_by_position(const ElementIdentifier element_id,
                   const GraphicStyle &style) const {
    if (!style.horizontal_position.has_value() ||
        !style.text_wrap.has_value() ||
        (*style.text_wrap != TextWrap::before &&
         *style.text_wrap != TextWrap::after)) {
      return std::nullopt;
    }
    const std::string_view wrap =
        m_document->style_registry()
            .graphic_attribute(get_style_name(element_id), "style:wrap")
            .value();
    if (wrap.empty()) {
      return std::nullopt;
    }
    // LibreOffice does not read `biggest`
    const bool both =
        wrap == "dynamic" || wrap == "parallel" || wrap == "biggest";
    switch (*style.horizontal_position) {
    case HorizontalAlign::left:
      return both || wrap == "right" ? TextWrap::after : TextWrap::none;
    case HorizontalAlign::right:
      return both || wrap == "left" ? TextWrap::before : TextWrap::none;
    default:
      return TextWrap::none;
    }
  }

  Document *m_document{nullptr};
  SheetEdits m_edits;
  mutable std::mutex m_charts_mutex;
  mutable std::unordered_map<ElementIdentifier, std::optional<std::string>>
      m_charts;

  [[nodiscard]] pugi::xml_node
  get_node(const ElementIdentifier element_id) const {
    return m_registry->element_at(element_id).node;
  }

  /// The element of @p type under @p root that @p node is.
  [[nodiscard]] ElementIdentifier find_element_(const ElementIdentifier root,
                                                const pugi::xml_node node,
                                                const ElementType type) const {
    for (ElementIdentifier child = element_first_child(root);
         child != null_element_id; child = element_next_sibling(child)) {
      if (element_type(child) == type && get_node(child) == node) {
        return child;
      }
      if (const ElementIdentifier found = find_element_(child, node, type);
          found != null_element_id) {
        return found;
      }
    }
    return null_element_id;
  }

  /// The attribute where @p node repeats at all, none where it covers one.
  static void set_repeat(pugi::xml_node node, const char *attribute,
                         const std::uint32_t repeated) {
    node.remove_attribute(attribute);
    if (repeated > 1) {
      node.append_attribute(attribute).set_value(repeated);
    }
  }

  /// Cuts the run [@p begin, @p end) so @p at stands alone, copying the parts
  /// around it. @p node stays as the one at @p at, so its element survives.
  static void split_run(pugi::xml_node node, const char *attribute,
                        const std::uint32_t begin, const std::uint32_t end,
                        const std::uint32_t at) {
    if (end > at + 1) {
      set_repeat(node.parent().insert_copy_after(node, node), attribute,
                 end - at - 1);
    }
    if (at > begin) {
      set_repeat(node.parent().insert_copy_before(node, node), attribute,
                 at - begin);
    }
    set_repeat(node, attribute, 1);
  }

  /// Cuts the row run @p row is one position of, so its node stands for that
  /// row alone, and hands that node back. The caller reindexes.
  static pugi::xml_node split_row_at(const ElementRegistry::Sheet &sheet,
                                     const std::uint32_t row) {
    const ElementRegistry::Sheet::Row *row_entry = sheet.row(row);
    const std::size_t row_index = row_entry - sheet.rows.data();
    const std::uint32_t row_begin =
        row_index == 0 ? 0 : sheet.rows[row_index - 1].end;

    split_run(row_entry->node, "table:number-rows-repeated", row_begin,
              row_entry->end, row);

    return row_entry->node;
  }

  /// Whether a span covers (@p column, @p row). The index holds no covered
  /// cell, so the row's dom is asked ([ODF 1.2] 9.1.5).
  [[nodiscard]] bool is_covered(const ElementIdentifier sheet_id,
                                const std::uint32_t column,
                                const std::uint32_t row) const {
    const ElementRegistry::Sheet::Row *row_entry =
        m_registry->sheet_element_at(sheet_id).row(row);
    if (row_entry == nullptr) {
      return false;
    }
    std::uint32_t begin = 0;
    for (const pugi::xml_node cell : row_entry->node.children()) {
      const std::string_view name = cell.name();
      if (name != "table:table-cell" && name != "table:covered-table-cell") {
        continue;
      }
      begin += cell.attribute("table:number-columns-repeated").as_uint(1);
      if (column < begin) {
        return name == "table:covered-table-cell";
      }
    }
    return false;
  }

  /// Gives (@p column, @p row) an element of its own: cuts the row and the
  /// cell run it is one position of, and states the `text:p` an empty cell
  /// has none of. Reindexes: every pointer read before is stale.
  [[nodiscard]] ElementIdentifier claim_cell(const ElementIdentifier sheet_id,
                                             const std::uint32_t column,
                                             const std::uint32_t row) {
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(sheet_id);

    const ElementRegistry::Sheet::Cell *cell_entry = sheet.cell(column, row);
    pugi::xml_node cell_node = cell_entry->node;
    // not the end of the cell before: a span leaves a gap after that one
    const std::uint32_t cell_begin =
        cell_entry->end -
        cell_node.attribute("table:number-columns-repeated").as_uint(1);

    // the row first: the cell keeps its node, so its own run is unmoved
    split_row_at(sheet, row);
    split_run(cell_node, "table:number-columns-repeated", cell_begin,
              cell_entry->end, column);

    if (!cell_node.first_child()) {
      cell_node.append_child("text:p"); // a node with no content gets none
    }

    reindex_sheet(*m_registry, sheet_id);

    return m_registry->sheet_element_at(sheet_id).cell(column, row)->element_id;
  }

  /// What has to follow a `table:table-row` under a `table:table`, and what
  /// has to follow a `table:table-column` ([ODF 1.2] 9.1.2 orders them).
  static constexpr std::array after_rows{
      std::string_view("table:named-expressions")};
  static constexpr std::array after_columns{
      std::string_view("table:table-header-rows"),
      std::string_view("table:table-rows"),
      std::string_view("table:table-row-group"),
      std::string_view("table:table-row"),
      std::string_view("table:named-expressions")};

  /// A new @p name child of @p table, before the first one that has to follow
  /// it.
  static pugi::xml_node
  insert_ordered(pugi::xml_node table, const char *name,
                 const std::span<const std::string_view> after) {
    for (const pugi::xml_node child : table.children()) {
      if (std::ranges::contains(after, std::string_view(child.name()))) {
        return table.insert_child_before(name, child);
      }
    }
    return table.append_child(name);
  }

  static void append_empty_cells(pugi::xml_node row,
                                 const std::uint32_t repeated) {
    set_repeat(row.append_child("table:table-cell"),
               "table:number-columns-repeated", repeated);
  }

  /// Declares the columns the sheet stops before, so its extent reaches
  /// @p column ([ODF 1.2] 9.1.6).
  static void grow_columns(pugi::xml_node sheet_node,
                           ElementRegistry::Sheet &sheet,
                           const std::uint32_t column) {
    if (column < sheet.dimensions.columns) {
      return;
    }
    const std::uint32_t repeated = column + 1 - sheet.dimensions.columns;

    // every declaration comes before the rows, so this lands after all of them
    pugi::xml_node node =
        insert_ordered(sheet_node, "table:table-column", after_columns);
    set_repeat(node, "table:number-columns-repeated", repeated);

    sheet.register_column(sheet.dimensions.columns, repeated, node);
    sheet.dimensions.columns = column + 1;
  }

  /// States the rows and the cells the sheet stops before, so (@p column,
  /// @p row) is a cell of its own holding the `text:p` a value needs.
  /// Reindexes: every pointer read before is stale.
  [[nodiscard]] ElementIdentifier grow_to_cell(const ElementIdentifier sheet_id,
                                               const std::uint32_t column,
                                               const std::uint32_t row) {
    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(sheet_id);
    pugi::xml_node sheet_node = get_node(sheet_id);

    pugi::xml_node row_node;
    std::uint32_t cells_end = 0;

    if (const ElementRegistry::Sheet::Row *row_entry = sheet.row(row);
        row_entry == nullptr) {
      const std::uint32_t rows_end =
          sheet.rows.empty() ? 0 : sheet.rows.back().end;
      if (row > rows_end) {
        // a row states at least one cell, so the filler holds an empty one
        pugi::xml_node filler =
            insert_ordered(sheet_node, "table:table-row", after_rows);
        set_repeat(filler, "table:number-rows-repeated", row - rows_end);
        append_empty_cells(filler, sheet.dimensions.columns);
      }
      row_node = insert_ordered(sheet_node, "table:table-row", after_rows);
    } else {
      // its cells stand for every position the row repeats over
      row_node = split_row_at(sheet, row);
      // the index holds no covered cell, and a row may end in one
      const std::vector<Run> cells = cell_runs(row_node);
      cells_end = cells.empty() ? 0 : cells.back().end;
    }

    if (column > cells_end) {
      append_empty_cells(row_node, column - cells_end);
    }
    row_node.append_child("table:table-cell").append_child("text:p");

    grow_columns(sheet_node, sheet, column);
    reindex_sheet(*m_registry, sheet_id);

    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(sheet_id).cell(column, row);
    if (cell == nullptr || cell->element_id == null_element_id) {
      // a rowspan out of an earlier row can push the cell off the position;
      // what was appended is empty, so no reader sees a difference
      throw UnsupportedOperation();
    }
    return cell->element_id;
  }

  /// A new `text:span` around the nodes of @p element_id, taking its place in
  /// the tree.
  [[nodiscard]] ElementIdentifier
  wrap_in_span(const ElementIdentifier element_id) {
    const NodeSpan nodes = TreeEditor(*m_registry).node_span(element_id);
    pugi::xml_node span_node =
        nodes.first.parent().insert_child_before("text:span", nodes.first);
    // the moves invalidate `next_sibling`, so where the span ends is read first
    const pugi::xml_node end = nodes.last.next_sibling();
    for (pugi::xml_node node = nodes.first; node != end;) {
      const pugi::xml_node next = node.next_sibling();
      span_node.append_move(node);
      node = next;
    }

    const auto &[span_id, unused] =
        m_registry->create_element(ElementType::span, span_node);
    m_registry->insert_sibling_before(element_id, span_id);
    m_registry->unlink_child(element_id);
    m_registry->append_child(span_id, element_id);
    return span_id;
  }

  /// The only child of @p element_id, null where it has none or several.
  [[nodiscard]] ElementIdentifier
  only_child(const ElementIdentifier element_id) const {
    const ElementIdentifier child_id = element_first_child(element_id);
    return child_id != null_element_id &&
                   element_next_sibling(child_id) == null_element_id
               ? child_id
               : null_element_id;
  }

  /// Text, line breaks and spans of them, and nothing else, all the way down.
  [[nodiscard]] bool holds_plain_runs(const ElementIdentifier parent_id) const {
    for (ElementIdentifier child_id = element_first_child(parent_id);
         child_id != null_element_id;
         child_id = element_next_sibling(child_id)) {
      const ElementType type = element_type(child_id);
      if (type == ElementType::text || type == ElementType::line_break) {
        continue;
      }
      if (type != ElementType::span || !holds_plain_runs(child_id)) {
        return false;
      }
    }
    return true;
  }

  /// Whether a write can go through the cell: paragraphs of plain runs. A link
  /// or a drawing is content the write would take away unseen.
  [[nodiscard]] bool holds_plain_lines(const ElementIdentifier cell_id) {
    for (ElementIdentifier child_id = element_first_child(cell_id);
         child_id != null_element_id;
         child_id = element_next_sibling(child_id)) {
      if (element_type(child_id) != ElementType::paragraph ||
          !holds_plain_runs(child_id)) {
        return false;
      }
    }
    return true;
  }

  /// One `text:p` per line, as LibreOffice writes a cell. The first line goes
  /// through the cell's own run and keeps its style.
  void write_lines(const ElementIdentifier cell_id,
                   const std::string_view text) {
    const std::size_t first_end = text.find('\n');
    text_set_content(text_run_of(cell_id),
                     std::string(text.substr(0, first_end)));

    ElementIdentifier paragraph_id = element_first_child(cell_id);
    for (ElementIdentifier next_id = element_next_sibling(paragraph_id);
         next_id != null_element_id;
         next_id = element_next_sibling(paragraph_id)) {
      TreeEditor(*m_registry).discard(next_id);
    }

    for (std::size_t start = first_end; start != std::string_view::npos;) {
      const std::size_t end = text.find('\n', start + 1);
      const std::string_view line = text.substr(
          start + 1, end == std::string_view::npos ? end : end - start - 1);
      paragraph_id = TreeEditor(*m_registry).insert_sibling_after(paragraph_id);
      if (!line.empty()) {
        std::ignore = element_append_text(paragraph_id, std::string(line));
      }
      start = end;
    }
  }

  /// Reuses a sole text run to preserve its style; otherwise creates one,
  /// adding a paragraph if needed. Requires @ref holds_plain_lines.
  [[nodiscard]] ElementIdentifier text_run_of(const ElementIdentifier cell_id) {
    ElementIdentifier paragraph_id = element_first_child(cell_id);
    if (paragraph_id == null_element_id) {
      pugi::xml_node cell_node = get_node(cell_id);
      const auto &[new_id, unused] = m_registry->create_element(
          ElementType::paragraph, cell_node.append_child("text:p"));
      m_registry->append_child(cell_id, new_id);
      paragraph_id = new_id;
    }

    // the deepest element holding the whole content: writing through it keeps
    // the style it carries, as `spreadsheet.js::runOf` does on the page
    ElementIdentifier holder_id = paragraph_id;
    for (ElementIdentifier only_id = only_child(holder_id);
         only_id != null_element_id &&
         element_type(only_id) == ElementType::span;
         only_id = only_child(holder_id)) {
      holder_id = only_id;
    }

    if (const ElementIdentifier text_id = only_child(holder_id);
        text_id != null_element_id &&
        element_type(text_id) == ElementType::text) {
      return text_id;
    }

    pugi::xml_node holder_node = get_node(holder_id);
    m_registry->invalidate_children(holder_id);
    holder_node.remove_children();

    const pugi::xml_node text_node =
        holder_node.append_child(pugi::xml_node_type::node_pcdata);
    const auto &[new_id, unused1, unused2] =
        m_registry->create_text_element(text_node, text_node);
    m_registry->append_child(holder_id, new_id);
    return new_id;
  }

  /// The image's base64 bytes where the markup carries them itself.
  [[nodiscard]] pugi::xml_node
  image_data(const ElementIdentifier element_id) const {
    const pugi::xml_node data =
        get_node(element_id).child("office:binary-data");
    return data.text().empty() ? pugi::xml_node() : data;
  }

  [[nodiscard]] bool is_object(const ElementIdentifier element_id) const {
    return std::strcmp(get_node(element_id).name(), "draw:object") == 0;
  }

  /// The `draw:image` the producer wrote beside the object (10.4.6.2), which
  /// is what draws where the object itself cannot be read.
  [[nodiscard]] std::optional<std::string>
  replacement_href(const ElementIdentifier element_id) const {
    if (chart_svg(element_id).has_value()) {
      return {};
    }
    const pugi::xml_attribute href = get_node(element_id)
                                         .parent()
                                         .child("draw:image")
                                         .attribute("xlink:href");
    if (!href) {
      return {};
    }
    return href.value();
  }

  [[nodiscard]] std::optional<File>
  object_file(const ElementIdentifier element_id) const {
    if (const std::optional<std::string> svg = chart_svg(element_id);
        svg.has_value()) {
      return File(std::make_shared<MemoryFile>(*svg));
    }
    const std::optional<std::string> replacement = replacement_href(element_id);
    return replacement.has_value() ? package_file(*replacement) : std::nullopt;
  }

  [[nodiscard]] std::optional<AbsPath>
  object_part(const ElementIdentifier element_id) const {
    const char *href = get_node(element_id).attribute("xlink:href").value();
    if (href[0] == '\0' || m_document->as_filesystem() == nullptr) {
      return {};
    }
    try {
      AbsPath path = Path(href).make_absolute().join(RelPath("content.xml"));
      if (m_document->as_filesystem()->is_file(path)) {
        return path;
      }
    } catch (...) { // NOLINT(bugprone-empty-catch): no part of its own
    }
    return {};
  }

  /// The object's own part rendered, or nothing where it holds no chart. Kept,
  /// because `image_is_internal`, the resource and the `src` each ask for it.
  [[nodiscard]] const std::optional<std::string> &
  chart_svg(const ElementIdentifier element_id) const {
    const std::lock_guard lock(m_charts_mutex);
    if (const auto it = m_charts.find(element_id); it != m_charts.end()) {
      return it->second;
    }
    std::optional<std::string> result;
    if (const std::optional<AbsPath> path = object_part(element_id);
        path.has_value()) {
      try {
        const pugi::xml_document content =
            parse_xml(*m_document->as_filesystem()->open(*path));
        result = render_chart(content.document_element());
      } catch (...) { // NOLINT(bugprone-empty-catch): no chart we can read
      }
    }
    return m_charts.emplace(element_id, std::move(result)).first->second;
  }

  [[nodiscard]] static std::string get_text(const pugi::xml_node node) {
    if (node.type() == pugi::node_pcdata) {
      return node.value();
    }

    const std::string name = node.name();
    if (name == "text:s") {
      const std::size_t count = node.attribute("text:c").as_uint(1);
      return std::string(count, ' ');
    }
    if (name == "text:tab") {
      return "\t";
    }
    return "";
  }

  [[nodiscard]] const char *
  get_style_name(const ElementIdentifier element_id) const {
    const pugi::xml_node node = get_node(element_id);
    for (const pugi::xml_attribute attribute : node.attributes()) {
      if (util::string::ends_with(attribute.name(), ":style-name")) {
        return attribute.value();
      }
    }
    return {};
  }

  [[nodiscard]] ResolvedStyle
  get_partial_style(const ElementIdentifier element_id) const {
    if (m_registry->sheet_cell_element(element_id) != nullptr) {
      // the id's position, not the anchor's: the column default is per column
      return get_partial_cell_style(element_parent(element_id), element_id,
                                    sheet_cell_position(element_id));
    }
    if (const char *style_name = get_style_name(element_id);
        style_name != nullptr) {
      if (const Style *style = m_document->style_registry().style(style_name)) {
        return style->resolved();
      }
    }
    return {};
  }

  [[nodiscard]] ResolvedStyle
  get_intermediate_style(const ElementIdentifier element_id) const {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id) {
      return get_partial_style(element_id);
    }
    ResolvedStyle base = get_intermediate_style(parent_id);
    // LibreOffice draws a link in its link colour over an automatic one
    if (std::optional<Color> &colour = base.text_style.font_color;
        colour.has_value() && colour->alpha == 0 &&
        element_type(element_id) == ElementType::link) {
      colour.reset();
    }
    base.override(get_partial_style(element_id));
    return base;
  }

  [[nodiscard]] ResolvedStyle
  get_partial_cell_style(const ElementIdentifier sheet_id,
                         const ElementIdentifier cell_id,
                         const TablePosition &position) const {
    if (const char *style_name = cell_style_name(sheet_id, cell_id, position);
        style_name != nullptr) {
      if (const Style *style = m_document->style_registry().style(style_name);
          style != nullptr) {
        return style->resolved();
      }
    }
    return {};
  }

  /// The code of the cell's data style. Nothing where the cell has none.
  [[nodiscard]] std::optional<std::string>
  data_style_code(const ElementIdentifier sheet_id,
                  const ElementIdentifier cell_id,
                  const TablePosition &position) const {
    const StyleRegistry &styles = m_document->style_registry();
    const pugi::xml_node data_style =
        styles.cell_data_style(cell_style_name(sheet_id, cell_id, position));
    if (!data_style) {
      return std::nullopt;
    }
    return format_code(data_style, [&styles](const std::string_view name) {
      return styles.data_style_node(name);
    });
  }

  /// What the cell's data style shows a number as. Nothing where the cell
  /// has no data style, or one whose code does not parse.
  [[nodiscard]] std::optional<number_format::Category>
  data_category(const ElementIdentifier sheet_id,
                const ElementIdentifier cell_id,
                const TablePosition &position) const {
    const std::optional<std::string> code =
        data_style_code(sheet_id, cell_id, position);
    if (!code.has_value()) {
      return std::nullopt;
    }
    try {
      return number_format::Format(*code).category();
    } catch (const std::invalid_argument &) {
      return std::nullopt;
    }
  }

  /// Formats numbers, dates and times using the matching data style and its
  /// language. Returns null if the style does not match the value type.
  [[nodiscard]] std::optional<std::string>
  shown_value(const ElementIdentifier sheet_id, const ElementIdentifier cell_id,
              const TablePosition &position, const CellValue &value) const {
    const bool dated =
        value.type() == ValueType::date || value.type() == ValueType::time;
    if (value.type() != ValueType::float_number && !dated) {
      return std::nullopt;
    }
    const StyleRegistry &styles = m_document->style_registry();
    const pugi::xml_node data_style =
        styles.cell_data_style(cell_style_name(sheet_id, cell_id, position));
    if (!data_style) {
      return std::nullopt;
    }
    const std::optional<std::string> code =
        format_code(data_style, [&styles](const std::string_view name) {
          return styles.data_style_node(name);
        });
    if (!code.has_value()) {
      return std::nullopt;
    }
    try {
      const number_format::Format format(*code);
      if ((format.category() != number_format::Category::number) != dated) {
        return std::nullopt;
      }
      // a time of day has no date to move onto the 1900 system
      const bool day_part =
          value.type() == ValueType::date && value.number() >= 1;
      return format.format(
          day_part ? number_format::serial_from_days(
                         value.number(), number_format::Epoch::from_1900)
                   : value.number(),
          number_format::Epoch::from_1900,
          number_format::symbols_of(
              data_style_locale(data_style)
                  .value_or(m_document->locale().value_or(""))));
    } catch (const std::invalid_argument &) {
      return std::nullopt;
    }
  }

  /// The style the cell shows: its own, else its row's or its column's
  /// default. Null where none of them names one.
  [[nodiscard]] const char *
  cell_style_name(const ElementIdentifier sheet_id,
                  const ElementIdentifier cell_id,
                  const TablePosition &position) const {
    const char *style_name = nullptr;

    if (cell_id != null_element_id) {
      if (const pugi::xml_attribute attribute =
              get_node(cell_id).attribute("table:style-name");
          attribute) {
        style_name = attribute.value();
      }
    }

    const auto [column, row] = position;
    const ElementRegistry::Sheet &sheet_registry =
        m_registry->sheet_element_at(sheet_id);

    if (style_name == nullptr) {
      const pugi::xml_node cell_node = sheet_registry.cell_node(column, row);
      if (const pugi::xml_attribute attribute =
              cell_node.attribute("table:style-name");
          attribute) {
        style_name = attribute.value();
      }
    }

    if (style_name == nullptr) {
      const pugi::xml_node row_node = sheet_registry.row_node(row);
      if (const pugi::xml_attribute attribute =
              row_node.attribute("table:default-cell-style-name");
          attribute) {
        style_name = attribute.value();
      }
    }
    if (style_name == nullptr) {
      const pugi::xml_node column_node = sheet_registry.column_node(column);
      if (const pugi::xml_attribute attribute =
              column_node.attribute("table:default-cell-style-name");
          attribute) {
        style_name = attribute.value();
      }
    }

    return style_name;
  }
};

EngineAdapters create_adapters(Document &document, ElementRegistry &registry) {
  auto adapter = std::make_unique<ElementAdapter>(document, registry);
  ElementAdapter *raw = adapter.get();
  return {.element = std::move(adapter),
          .spreadsheet_view = raw,
          .presentation_view = raw,
          .drawing_view = raw,
          .element_editor = raw,
          .spreadsheet_editor = raw,
          .presentation_editor = raw,
          .drawing_editor = raw};
}

} // namespace

formula::Settings Document::formula_settings() const {
  formula::Settings result{.dialect = formula::Dialect::libreoffice,
                           .case_sensitive = true,
                           .wildcards = false,
                           .regular_expressions = true};
  const pugi::xml_node settings = body_content(m_content_xml.document_element())
                                      .child("table:calculation-settings");
  const auto flag = [&](const char *name, const bool unstated) {
    const pugi::xml_attribute attribute = settings.attribute(name);
    return attribute ? std::string_view(attribute.value()) == "true" : unstated;
  };
  result.case_sensitive = flag("table:case-sensitive", result.case_sensitive);
  result.wildcards = flag("table:use-wildcards", result.wildcards);
  result.regular_expressions =
      flag("table:use-regular-expressions", result.regular_expressions);
  result.whole_cell =
      flag("table:search-criteria-must-apply-to-whole-cell", result.whole_cell);
  result.null_year =
      settings.attribute("table:null-year").as_llong(result.null_year);
  if (const std::optional<double> days =
          date_days(settings.child("table:null-date")
                        .attribute("table:date-value")
                        .value());
      days.has_value()) {
    result.null_date = static_cast<std::int64_t>(*days);
  }
  // the application that computed the cached results
  result.boolean_word = boolean_word_of(m_generator);
  // [ODF 1.2] 19.636 `table:iteration`
  if (const pugi::xml_node iteration = settings.child("table:iteration");
      std::string_view(iteration.attribute("table:status").value()) ==
      "enable") {
    result.iteration = formula::Iteration{
        iteration.attribute("table:steps").as_uint(100),
        iteration.attribute("table:maximum-difference").as_double(0.001)};
  }
  return result;
}

std::vector<formula::Name> Document::formula_names() const {
  std::vector<formula::Name> result;
  const auto collect = [&](const pugi::xml_node names,
                           const std::optional<std::uint32_t> sheet) {
    for (const pugi::xml_node name : names.children()) {
      const std::string_view kind = name.name();
      if (kind == "table:named-range") {
        // an address is a reference without its brackets ([ODF 1.2] 9.2.5)
        result.push_back(formula::Name{
            name.attribute("table:name").value(), sheet,
            "[" +
                std::string(
                    name.attribute("table:cell-range-address").value()) +
                "]"});
      } else if (kind == "table:named-expression") {
        result.push_back(
            formula::Name{name.attribute("table:name").value(), sheet,
                          name.attribute("table:expression").value()});
      }
    }
  };
  const pugi::xml_node spreadsheet =
      body_content(m_content_xml.document_element());
  collect(spreadsheet.child("table:named-expressions"), std::nullopt);
  std::uint32_t ordinal = 0;
  for (const pugi::xml_node table : spreadsheet.children("table:table")) {
    collect(table.child("table:named-expressions"), ordinal++);
  }
  return result;
}

} // namespace odr::internal::odf
