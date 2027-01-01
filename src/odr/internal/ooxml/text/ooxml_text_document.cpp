#include <odr/internal/ooxml/text/ooxml_text_document.hpp>

#include <odr/exceptions.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/pen_stroke.hpp>
#include <odr/internal/ooxml/ooxml_crypto.hpp>
#include <odr/internal/ooxml/ooxml_geometry.hpp>
#include <odr/internal/ooxml/ooxml_namespace.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/text/ooxml_text_parser.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/xml/xml_tree_edit.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace odr::internal::ooxml::text {

namespace {
EngineAdapters create_adapters(Document &document, ElementRegistry &registry);

/// `w:top` and `w:bottom` are signed: a negative margin lets the header flow
/// into the body, which as a CSS margin would push the text off the page.
std::optional<Measure> read_page_margin(const pugi::xml_attribute attribute) {
  const std::optional<Measure> margin = read_twips_attribute(attribute);
  if (margin.has_value() && margin->magnitude() < 0) {
    return Measure(0, margin->unit());
  }
  return margin;
}

/// The `w:id` of every `w:commentReference` under @p node.
std::unordered_set<std::string> comment_references(const pugi::xml_node node) {
  std::unordered_set<std::string> result;
  for (const pugi::xpath_node reference :
       node.select_nodes(".//w:commentReference")) {
    result.emplace(reference.node().attribute("w:id").value());
  }
  return result;
}

/// @p comments without those whose references an edit removed, so that an
/// undo could still bring them back.
pugi::xml_document live_comments(const pugi::xml_document &document,
                                 const pugi::xml_document &comments) {
  pugi::xml_document result;
  result.reset(comments);
  const std::unordered_set<std::string> live =
      comment_references(document.document_element());
  const std::unordered_set<std::string> removed =
      comment_references(document.child(xml::parking_name));
  pugi::xml_node root = result.document_element();
  for (pugi::xml_node comment = root.child("w:comment"); comment;) {
    const pugi::xml_node next = comment.next_sibling("w:comment");
    const std::string id = comment.attribute("w:id").value();
    if (removed.contains(id) && !live.contains(id)) {
      root.remove_child(comment);
    }
    comment = next;
  }
  return result;
}

/// [ECMA-376] 17.6.17 `w:sectPr`. The body's own are the *last* section's, so
/// the first in document order is the one the document opens with.
pugi::xml_node first_section(const pugi::xml_node body) {
  return body.select_node(".//w:sectPr").node();
}

PageLayout read_page_layout(const pugi::xml_node section_properties) {
  PageLayout result;

  const pugi::xml_node page_size = section_properties.child("w:pgSz");
  result.width = read_twips_attribute(page_size.attribute("w:w"));
  result.height = read_twips_attribute(page_size.attribute("w:h"));
  if (const pugi::xml_attribute orientation = page_size.attribute("w:orient")) {
    result.print_orientation =
        std::strcmp("landscape", orientation.value()) == 0
            ? PrintOrientation::landscape
            : PrintOrientation::portrait;
  }

  result.direction =
      read_text_direction_attribute(section_properties.child("w:bidi"));

  const pugi::xml_node page_margin = section_properties.child("w:pgMar");
  result.margin.right = read_page_margin(page_margin.attribute("w:right"));
  result.margin.top = read_page_margin(page_margin.attribute("w:top"));
  result.margin.left = read_page_margin(page_margin.attribute("w:left"));
  result.margin.bottom = read_page_margin(page_margin.attribute("w:bottom"));

  return result;
}

/// Moves @p margin, up to the body, to the header or footer @p distance from
/// the edge ([ECMA-376] 17.6.11), and gives the rest to its @p min_height.
void make_room_for_marginal(std::optional<Measure> &margin,
                            std::optional<Measure> &min_height,
                            const pugi::xml_attribute distance) {
  const std::optional<Measure> edge = read_page_margin(distance);
  if (!margin.has_value() || !edge.has_value()) {
    return;
  }
  min_height = Measure(std::max(0.0, margin->magnitude() - edge->magnitude()),
                       margin->unit());
  margin = edge;
}

/// Whether @p instruction is a `PAGE` field ([ECMA-376] 17.16.5.44).
bool is_page_field(const std::string_view instruction) {
  const std::string_view trimmed = util::string::trim_view(instruction);
  return util::string::to_lower(
             trimmed.substr(0, trimmed.find_first_of(" \t\r\n\\"))) == "page";
}

/// Empties the saved results under @p part that depend on a `PAGE` field, as
/// the part is shown on every page.
void clear_page_numbers(const pugi::xml_node part) {
  struct Field final {
    std::string instruction;
    bool shows_page{false};
    bool in_result{false};
  };
  std::vector<Field> open;
  pugi::xpath_node_set nodes = part.select_nodes(
      ".//w:fldSimple | .//w:fldChar | .//w:instrText | .//w:t");
  nodes.sort();
  for (const pugi::xpath_node &found : nodes) {
    const pugi::xml_node node = found.node();
    const std::string_view name = node.name();
    if (name == "w:fldSimple") {
      if (is_page_field(node.attribute("w:instr").value())) {
        for (const pugi::xpath_node &text : node.select_nodes(".//w:t")) {
          text.node().text().set("");
        }
      }
    } else if (name == "w:t") {
      if (std::ranges::any_of(open, [](const Field &field) {
            return field.in_result && field.shows_page;
          })) {
        node.text().set("");
      }
    } else if (std::string_view(node.attribute("w:fldCharType").value()) ==
               "begin") {
      open.emplace_back();
    } else if (open.empty()) {
      continue;
    } else if (name == "w:instrText") {
      open.back().instruction += node.text().get();
    } else if (std::string_view(node.attribute("w:fldCharType").value()) ==
               "separate") {
      Field &field = open.back();
      field.in_result = true;
      field.shows_page = field.shows_page || is_page_field(field.instruction);
    } else {
      const bool shows_page = open.back().shows_page;
      open.pop_back();
      // an instruction computes with the field nested in it
      if (shows_page && !open.empty() && !open.back().in_result) {
        open.back().shows_page = true;
      }
    }
  }
}

/// [ECMA-376] 17.9.6 `CT_Lvl`: a sequence.
constexpr std::array<std::string_view, 12> level_property_order{
    "w:start",  "w:numFmt", "w:lvlRestart", "w:pStyle",
    "w:isLgl",  "w:suff",   "w:lvlText",    "w:lvlPicBulletId",
    "w:legacy", "w:lvlJc",  "w:pPr",        "w:rPr"};

/// `w:numFmt` of @p format, which numbers.
const char *number_format_code(const ListNumberFormat format) {
  switch (format) {
  case ListNumberFormat::decimal_zero:
    return "decimalZero";
  case ListNumberFormat::letter_lower:
    return "lowerLetter";
  case ListNumberFormat::letter_upper:
    return "upperLetter";
  case ListNumberFormat::roman_lower:
    return "lowerRoman";
  case ListNumberFormat::roman_upper:
    return "upperRoman";
  default:
    return "decimal";
  }
}

/// The child @p name of @p lvl, put at its place where it is missing.
pugi::xml_node level_property(const pugi::xml_node lvl, const char *name) {
  const pugi::xml_node found = lvl.child(name);
  return found ? found
               : xml::insert_in_sequence(lvl, name, level_property_order);
}

} // namespace

Document::Document(std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : internal::Document(FileType::office_open_xml_document, DocumentType::text,
                         std::move(files), encryption_state,
                         std::move(archive)) {
  m_document_xml = parse_part(*m_files, AbsPath("/word/document.xml"));
  if (m_files->is_file(AbsPath("/word/styles.xml"))) {
    m_styles_xml = parse_part(*m_files, AbsPath("/word/styles.xml"));
  }

  // Optional: a document without a single list carries no numbering part.
  if (m_files->exists(AbsPath("/word/numbering.xml"))) {
    m_numbering_xml = parse_part(*m_files, AbsPath("/word/numbering.xml"));
  }

  m_document_relations =
      parse_relationships(*m_files, AbsPath("/word/document.xml"));

  const pugi::xml_node section =
      first_section(m_document_xml.document_element().child("w:body"));
  m_page_layout = read_page_layout(section);

  if (const auto path = parse_relationship_target(
          *m_files, AbsPath("/word/document.xml"), "comments");
      path.has_value() && m_files->is_file(*path)) {
    m_comments_xml = parse_part(*m_files, *path);
    m_comments_path = *path;
    m_element_registry.set_comments(m_comments_xml.document_element());
  }

  m_numbering_registry = NumberingRegistry(m_numbering_xml.document_element(),
                                           m_styles_xml.document_element());
  m_root_element =
      parse_tree(m_element_registry, m_numbering_registry,
                 m_document_xml.document_element().child("w:body"));

  pugi::xml_document theme;
  if (const auto path = parse_relationship_target(
          *m_files, AbsPath("/word/document.xml"), "theme");
      path.has_value() && m_files->is_file(*path)) {
    theme = parse_part(*m_files, *path);
  }
  m_style_registry =
      StyleRegistry(m_styles_xml.document_element(), theme.document_element());

  resolve_list_numbering(m_element_registry, m_numbering_registry,
                         m_root_element);
  load_master_page_(section);

  set_adapters_(create_adapters(*this, m_element_registry));
}

void Document::load_master_page_(const pugi::xml_node section) {
  const auto load = [&](const char *name, const char *type) {
    return load_marginal_(
        section.find_child_by_attribute(name, "w:type", type));
  };
  MasterPage page{.header = load("w:headerReference", "default"),
                  .footer = load("w:footerReference", "default")};
  if (read_on_off_attribute(section.child("w:titlePg"))) {
    page.first_header = load("w:headerReference", "first");
    page.first_footer = load("w:footerReference", "first");
    // [ECMA-376] 17.10.6: of the two, one that is not there is blank
    for (const auto &[any, first] :
         {std::pair{&page.header, &page.first_header},
          std::pair{&page.footer, &page.first_footer}}) {
      if (*any == *first) {
        continue; // neither is there
      }
      for (ElementIdentifier *id : {any, first}) {
        if (*id == null_element_id) {
          *id = std::get<0>(
              m_element_registry.create_element(ElementType::group, {}));
        }
      }
    }
  }

  const pugi::xml_node margins = section.child("w:pgMar");
  if (page.header != null_element_id) {
    make_room_for_marginal(m_page_layout.margin.top,
                           m_page_layout.header_min_height,
                           margins.attribute("w:header"));
  }
  if (page.footer != null_element_id) {
    make_room_for_marginal(m_page_layout.margin.bottom,
                           m_page_layout.footer_min_height,
                           margins.attribute("w:footer"));
    m_page_layout.footer_at_bottom = true;
  }
  if (page.header != null_element_id || page.footer != null_element_id) {
    page.id = std::get<0>(
        m_element_registry.create_element(ElementType::master_page, {}));
  }
  m_master_page = page;
}

ElementIdentifier Document::load_marginal_(const pugi::xml_node reference) {
  const auto target =
      m_document_relations.find(reference.attribute("r:id").value());
  if (target == m_document_relations.end()) {
    return null_element_id;
  }
  try {
    const AbsPath path =
        resolve_part_path(AbsPath("/word/document.xml"), target->second);
    m_marginal_parts.push_back(
        MarginalPart{.path = path,
                     .xml = parse_part(*m_files, path),
                     .relations = parse_relationships(*m_files, path)});
  } catch (const std::exception &) {
    // the document is worth showing without it
    return null_element_id;
  }
  const MarginalPart &part = m_marginal_parts.back();
  clear_page_numbers(part.xml);
  // an alignment tab, which the parser does not know
  for (const pugi::xpath_node &tab : part.xml.select_nodes("//w:ptab")) {
    tab.node().set_name("w:tab");
  }
  const ElementIdentifier id = parse_tree(
      m_element_registry, m_numbering_registry, part.xml.document_element());
  resolve_list_numbering(m_element_registry, m_numbering_registry, id);
  return id;
}

const Document::MarginalPart *
Document::marginal_part_(const pugi::xml_node node) const {
  const auto it =
      std::ranges::find_if(m_marginal_parts, [&](const MarginalPart &part) {
        return node.root() == part.xml;
      });
  return it == m_marginal_parts.end() ? nullptr : &*it;
}

ElementRegistry &Document::element_registry() { return m_element_registry; }

const NumberingRegistry &Document::numbering_registry() const {
  return m_numbering_registry;
}

StyleRegistry &Document::style_registry() { return m_style_registry; }

const ElementRegistry &Document::element_registry() const {
  return m_element_registry;
}

const StyleRegistry &Document::style_registry() const {
  return m_style_registry;
}

const AbsPath &Document::part_path(const pugi::xml_node node) const {
  static const AbsPath document_path("/word/document.xml");
  const MarginalPart *part = marginal_part_(node);
  return part != nullptr ? part->path : document_path;
}

const Relations &Document::part_relations(const pugi::xml_node node) const {
  const MarginalPart *part = marginal_part_(node);
  return part != nullptr ? part->relations : m_document_relations;
}

bool Document::is_marginal(const pugi::xml_node node) const {
  return marginal_part_(node) != nullptr;
}

const PageLayout &Document::page_layout() const { return m_page_layout; }

const Document::MasterPage &Document::master_page() const {
  return m_master_page;
}

bool Document::is_editable() const noexcept { return true; }

std::vector<abstract::EmbeddedFont> Document::embedded_fonts() const {
  std::vector<abstract::EmbeddedFont> result;
  const AbsPath table("/word/fontTable.xml");
  if (!m_files->is_file(table)) {
    return result;
  }
  const pugi::xml_document xml = parse_part(*m_files, table);
  const Relations relations = parse_relationships(*m_files, table);
  for (const pugi::xml_node font : xml.document_element().children("w:font")) {
    for (const auto &[name, weight, style] :
         {std::tuple{"w:embedRegular", FontWeight::normal, FontStyle::normal},
          std::tuple{"w:embedBold", FontWeight::bold, FontStyle::normal},
          std::tuple{"w:embedItalic", FontWeight::normal, FontStyle::italic},
          std::tuple{"w:embedBoldItalic", FontWeight::bold,
                     FontStyle::italic}}) {
      const pugi::xml_node embed = font.child(name);
      const auto target = relations.find(embed.attribute("r:id").value());
      if (!embed || target == relations.end()) {
        continue;
      }
      const AbsPath path = resolve_part_path(table, target->second);
      if (!m_files->is_file(path)) {
        continue;
      }
      result.push_back({.family = font.attribute("w:name").value(),
                        .weight = weight,
                        .style = style,
                        .name = path.string(),
                        .file = std::make_shared<MemoryFile>(deobfuscate_font(
                            util::stream::read(*m_files->open(path)->stream()),
                            embed.attribute("w:fontKey").value()))});
    }
  }
  return result;
}

bool Document::is_savable(const bool encrypted) const noexcept {
  return encrypted || !is_decrypted();
}

void Document::save(std::ostream &out) const {
  if (!is_savable(false)) {
    throw UnsupportedOperation();
  }
  write_package_(out);
}

void Document::save(std::ostream &out, const char *password) const {
  crypto::save_encrypted(out, password, [this](std::ostream &package) {
    write_package_(package);
  });
}

void Document::write_package_(std::ostream &out) const {
  const auto print = [](const pugi::xml_document &document) {
    std::stringstream content;
    xml::print_document(document, content);
    return content.str();
  };
  // the parts written here, in place of a file or, where there is none, new
  std::map<AbsPath, std::string> parts{
      {AbsPath("/word/document.xml"), print(m_document_xml)}};
  std::vector<Relationship> relationships = m_new_relationships;
  const AbsPath numbering_path("/word/numbering.xml");
  const bool new_numbering =
      m_numbering_changed && !m_files->exists(numbering_path);
  if (m_numbering_changed) {
    parts[numbering_path] = print(m_numbering_xml);
  }
  if (new_numbering) {
    relationships.push_back({.id = "odrNumbering",
                             .type = "http://schemas.openxmlformats.org/"
                                     "officeDocument/2006/relationships/"
                                     "numbering",
                             .target = "numbering.xml"});
  }
  const bool new_comments =
      m_comments_xml.document_element() && !m_files->exists(m_comments_path);
  if (m_comments_xml.document_element()) {
    parts[m_comments_path] =
        print(live_comments(m_document_xml, m_comments_xml));
  }
  if (new_comments) {
    relationships.push_back({.id = "odrComments",
                             .type = "http://schemas.openxmlformats.org/"
                                     "officeDocument/2006/relationships/"
                                     "comments",
                             .target = "comments.xml"});
  }
  const auto parse_or_make = [&](const AbsPath &path, const char *root,
                                 const char *ns) {
    pugi::xml_document result;
    if (m_files->is_file(path)) {
      result = parse_part(*m_files, path);
    } else {
      result.append_child(root).append_attribute("xmlns").set_value(ns);
    }
    return result;
  };
  if (new_numbering || new_comments || !m_new_defaults.empty()) {
    const AbsPath types_path("/[Content_Types].xml");
    pugi::xml_document types = parse_or_make(
        types_path, "Types",
        "http://schemas.openxmlformats.org/package/2006/content-types");
    pugi::xml_node root = types.document_element();
    for (const auto &[extension, content_type] : m_new_defaults) {
      if (!root.find_child_by_attribute("Default", "Extension",
                                        extension.c_str())) {
        pugi::xml_node type = root.prepend_child("Default");
        type.append_attribute("Extension").set_value(extension.c_str());
        type.append_attribute("ContentType").set_value(content_type.c_str());
      }
    }
    if (new_numbering) {
      pugi::xml_node type = root.append_child("Override");
      type.append_attribute("PartName").set_value("/word/numbering.xml");
      type.append_attribute("ContentType")
          .set_value("application/"
                     "vnd.openxmlformats-officedocument.wordprocessingml."
                     "numbering+xml");
    }
    if (new_comments) {
      pugi::xml_node type = root.append_child("Override");
      type.append_attribute("PartName").set_value("/word/comments.xml");
      type.append_attribute("ContentType")
          .set_value("application/"
                     "vnd.openxmlformats-officedocument.wordprocessingml."
                     "comments+xml");
    }
    parts[types_path] = print(types);
  }
  if (!relationships.empty()) {
    const AbsPath relations_path("/word/_rels/document.xml.rels");
    pugi::xml_document relations = parse_or_make(
        relations_path, "Relationships",
        "http://schemas.openxmlformats.org/package/2006/relationships");
    for (const Relationship &relationship : relationships) {
      pugi::xml_node relation =
          relations.document_element().append_child("Relationship");
      relation.append_attribute("Id").set_value(relationship.id.c_str());
      relation.append_attribute("Type").set_value(relationship.type.c_str());
      relation.append_attribute("Target").set_value(
          relationship.target.c_str());
    }
    parts[relations_path] = print(relations);
  }
  for (const auto &[abs_path, data] : added_files_()) {
    parts[abs_path] = data;
  }

  // TODO this would decrypt/inflate and encrypt/deflate again
  zip::ZipArchive archive;

  for (auto walker = m_files->file_walker(AbsPath("/")); !walker->end();
       walker->next()) {
    const AbsPath &abs_path = walker->path();
    RelPath rel_path = walker->path().rebase(AbsPath("/"));
    if (walker->is_directory()) {
      archive.insert_directory(std::end(archive), rel_path);
      continue;
    }
    if (const auto part = parts.find(abs_path); part != std::end(parts)) {
      archive.insert_file(std::end(archive), rel_path,
                          std::make_shared<MemoryFile>(part->second));
      parts.erase(part);
      continue;
    }
    archive.insert_file(std::end(archive), rel_path, m_files->open(abs_path));
  }
  for (const auto &[abs_path, content] : parts) {
    archive.insert_file(std::end(archive), abs_path.rebase(AbsPath("/")),
                        std::make_shared<MemoryFile>(content));
  }

  archive.save(out);
}

std::string Document::add_media(const abstract::NewImage &image) {
  const std::string extension =
      image.media_type.substr(image.media_type.find('/') + 1);
  const AbsPath path =
      free_path_(AbsPath("/word/media"), "odrImage", extension);
  add_file_(path, image.data);
  m_new_defaults.emplace(extension, image.media_type);
  std::string id;
  for (std::uint32_t n = 1; id.empty() || m_document_relations.contains(id);
       ++n) {
    id = "odrImage" + std::to_string(n);
  }
  const std::string target = path.rebase(AbsPath("/word")).string();
  m_document_relations[id] = target;
  m_new_relationships.push_back(
      {.id = id,
       .type = "http://schemas.openxmlformats.org/officeDocument/2006/"
               "relationships/image",
       .target = target});
  return id;
}

std::string Document::add_comment(const abstract::NewAnnotation &annotation) {
  if (!m_comments_xml.document_element()) {
    m_comments_xml.append_child("w:comments")
        .append_attribute("xmlns:w")
        .set_value("http://schemas.openxmlformats.org/wordprocessingml/2006/"
                   "main");
  }
  pugi::xml_node root = m_comments_xml.document_element();
  std::int64_t next = 0;
  for (const pugi::xml_node comment : root.children("w:comment")) {
    const auto id =
        static_cast<std::int64_t>(comment.attribute("w:id").as_llong());
    if (id == std::numeric_limits<std::int64_t>::max()) {
      throw std::overflow_error(
          "no comment identifier after the largest integer");
    }
    next = std::max(next, id + 1);
  }
  const std::string id = std::to_string(next);
  pugi::xml_node comment = root.append_child("w:comment");
  comment.append_attribute("w:id").set_value(id.c_str());
  comment.append_attribute("w:author").set_value(annotation.author.c_str());
  if (!annotation.date.empty()) {
    comment.append_attribute("w:date").set_value(annotation.date.c_str());
  }
  pugi::xml_node paragraph = comment.append_child("w:p");
  if (!annotation.text.empty()) {
    write_text_nodes(paragraph.append_child("w:r"), {}, annotation.text, "w");
  }
  m_element_registry.add_comment(id, comment);
  return id;
}

namespace {

constexpr const char *default_numbers = "odrNumbers";
constexpr const char *default_bullets = "odrBullets";
/// Word's step of a list level, in twentieths of a point.
constexpr std::int64_t list_level_step = 720;

} // namespace

std::optional<Measure> Document::list_indent(const std::string &num_id) const {
  const pugi::xml_node abstract =
      m_numbering_registry.abstract_numbering(num_id);
  const std::string_view name =
      abstract.child("w:name").attribute("w:val").value();
  const pugi::xml_attribute left =
      abstract.child("w:lvl").child("w:pPr").child("w:ind").attribute("w:left");
  if ((name != default_numbers && name != default_bullets) || !left) {
    return std::nullopt;
  }
  const std::int64_t twips = left.as_llong() - list_level_step;
  return twips == 0 ? std::nullopt
                    : std::optional(Measure(static_cast<double>(twips) / 20,
                                            DynamicUnit(KnownUnit::point)));
}

std::string Document::default_numbering(const ListType type,
                                        const std::optional<Measure> &indent) {
  const bool ordered = type == ListType::ordered;
  const char *name = ordered ? default_numbers : default_bullets;
  const std::int64_t first =
      indent.has_value()
          ? std::llround(indent->magnitude_in(KnownUnit::point) * 20)
          : 0;
  if (!m_numbering_xml.document_element()) {
    m_numbering_xml.append_child("w:numbering")
        .append_attribute("xmlns:w")
        .set_value(
            "http://schemas.openxmlformats.org/wordprocessingml/2006/main");
  }
  pugi::xml_node numbering = m_numbering_xml.document_element();

  std::uint32_t next_abstract_id = 0;
  for (const pugi::xml_node abstract : numbering.children("w:abstractNum")) {
    next_abstract_id = std::max(
        next_abstract_id, abstract.attribute("w:abstractNumId").as_uint() + 1);
  }
  std::uint32_t next_num_id = 1;
  for (const pugi::xml_node num : numbering.children("w:num")) {
    next_num_id = std::max(next_num_id, num.attribute("w:numId").as_uint() + 1);
  }

  // [ECMA-376] 17.9.17 `CT_Numbering`: every `w:abstractNum` before every
  // `w:num`
  const std::string abstract_id = std::to_string(next_abstract_id);
  const pugi::xml_node first_num = numbering.child("w:num");
  pugi::xml_node abstract =
      first_num ? numbering.insert_child_before("w:abstractNum", first_num)
                : numbering.append_child("w:abstractNum");
  abstract.append_attribute("w:abstractNumId").set_value(abstract_id.c_str());
  abstract.append_child("w:multiLevelType")
      .append_attribute("w:val")
      .set_value("hybridMultilevel");
  abstract.append_child("w:name").append_attribute("w:val").set_value(name);
  static constexpr std::array<const char *, 3> formats{"decimal", "lowerLetter",
                                                       "lowerRoman"};
  static constexpr std::array<const char *, 3> bullets{"•", "◦", "▪"};
  for (std::uint32_t level = 0; level < 9; ++level) {
    pugi::xml_node lvl = abstract.append_child("w:lvl");
    lvl.append_attribute("w:ilvl").set_value(level);
    lvl.append_child("w:start").append_attribute("w:val").set_value(1);
    lvl.append_child("w:numFmt")
        .append_attribute("w:val")
        .set_value(ordered ? formats.at(level % 3) : "bullet");
    const std::string text =
        ordered ? "%" + std::to_string(level + 1) + "." : bullets.at(level % 3);
    lvl.append_child("w:lvlText")
        .append_attribute("w:val")
        .set_value(text.c_str());
    lvl.append_child("w:lvlJc").append_attribute("w:val").set_value("left");
    pugi::xml_node ind = lvl.append_child("w:pPr").append_child("w:ind");
    ind.append_attribute("w:left").set_value(first +
                                             list_level_step * (level + 1));
    ind.append_attribute("w:hanging").set_value(360);
  }

  const std::string num_id = std::to_string(next_num_id);
  const pugi::xml_node cleanup = numbering.child("w:numIdMacAtCleanup");
  pugi::xml_node num = cleanup ? numbering.insert_child_before("w:num", cleanup)
                               : numbering.append_child("w:num");
  num.append_attribute("w:numId").set_value(num_id.c_str());
  num.append_child("w:abstractNumId")
      .append_attribute("w:val")
      .set_value(abstract_id.c_str());

  m_numbering_registry = NumberingRegistry(m_numbering_xml.document_element(),
                                           m_styles_xml.document_element());
  m_numbering_changed = true;
  return num_id;
}

void Document::set_numbering_label(const std::string &num_id,
                                   const std::uint32_t level,
                                   const ListLabel &label) {
  const ListNumberFormat current =
      m_numbering_registry.level(num_id, level).format();
  if (label.is_bulleted() != (current == ListNumberFormat::bullet) ||
      current == ListNumberFormat::none) {
    throw UnsupportedOperation();
  }
  const pugi::xml_node abstract =
      m_numbering_registry.abstract_numbering(num_id);
  const std::string_view abstract_id =
      abstract.attribute("w:abstractNumId").value();
  std::vector<pugi::xml_node> levels;
  for (const pugi::xml_node lvl : abstract.children("w:lvl")) {
    if (lvl.attribute("w:ilvl").as_uint() == level) {
      levels.push_back(lvl);
    }
  }
  if (levels.empty()) {
    throw UnsupportedOperation();
  }
  // an override of the level in a numbering of it would win over the change
  for (const pugi::xml_node num :
       m_numbering_xml.document_element().children("w:num")) {
    if (abstract_id !=
        num.child("w:abstractNumId").attribute("w:val").value()) {
      continue;
    }
    for (const pugi::xml_node override_node : num.children("w:lvlOverride")) {
      if (const pugi::xml_node lvl = override_node.child("w:lvl");
          lvl && override_node.attribute("w:ilvl").as_uint() == level) {
        levels.push_back(lvl);
      }
    }
  }
  for (const pugi::xml_node lvl : levels) {
    if (label.is_bulleted()) {
      // a glyph in Unicode, not in the symbol font the old one was in
      lvl.child("w:rPr").remove_child("w:rFonts");
      xml::set_attribute(level_property(lvl, "w:lvlText"), "w:val",
                         label.bullet().c_str());
    } else {
      xml::set_attribute(level_property(lvl, "w:numFmt"), "w:val",
                         number_format_code(label.number_format()));
    }
  }

  m_numbering_registry = NumberingRegistry(m_numbering_xml.document_element(),
                                           m_styles_xml.document_element());
  m_numbering_changed = true;
}

std::string Document::restart_numbering(const std::string &num_id,
                                        const std::uint32_t start) {
  pugi::xml_node numbering = m_numbering_xml.document_element();
  pugi::xml_node source;
  std::uint32_t next_num_id = 1;
  for (const pugi::xml_node num : numbering.children("w:num")) {
    next_num_id = std::max(next_num_id, num.attribute("w:numId").as_uint() + 1);
    if (num_id == num.attribute("w:numId").value()) {
      source = num;
    }
  }
  const std::string result = std::to_string(next_num_id);
  const pugi::xml_node cleanup = numbering.child("w:numIdMacAtCleanup");
  pugi::xml_node num = cleanup ? numbering.insert_copy_before(source, cleanup)
                               : numbering.append_copy(source);
  num.attribute("w:numId").set_value(result.c_str());

  pugi::xml_node level = num.find_child([](const pugi::xml_node child) {
    return std::string_view(child.name()) == "w:lvlOverride" &&
           child.attribute("w:ilvl").as_uint() == 0;
  });
  if (!level) {
    level = num.append_child("w:lvlOverride");
    level.append_attribute("w:ilvl").set_value(0);
  }
  // [ECMA-376] 17.9.8 `CT_NumLvl`: `w:startOverride` before `w:lvl`
  level.remove_child("w:startOverride");
  level.prepend_child("w:startOverride")
      .append_attribute("w:val")
      .set_value(start);

  m_numbering_registry = NumberingRegistry(m_numbering_xml.document_element(),
                                           m_styles_xml.document_element());
  m_numbering_changed = true;
  return result;
}

namespace {

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::TextRootView, abstract::MasterPageView,
    abstract::LineBreakView, abstract::ParagraphView, abstract::SpanView,
    abstract::TextView, abstract::LinkView, abstract::BookmarkView,
    abstract::AnnotationView, abstract::ListView, abstract::ListItemView,
    abstract::TableView, abstract::TableColumnView, abstract::TableRowView,
    abstract::TableCellView, abstract::FrameView, abstract::ImageView,
    abstract::ParagraphEditor, abstract::TextEditor, abstract::TableEditor,
    abstract::FrameEditor>;

using TreeEditor = xml::TreeEditor<ElementRegistry>;

/// [ECMA-376] 17.3.2.28 `CT_RPr`: a sequence, and Word refuses a file whose
/// run properties break it.
constexpr std::array<std::string_view, 39> run_property_order{
    "w:rStyle",
    "w:rFonts",
    "w:b",
    "w:bCs",
    "w:i",
    "w:iCs",
    "w:caps",
    "w:smallCaps",
    "w:strike",
    "w:dstrike",
    "w:outline",
    "w:shadow",
    "w:emboss",
    "w:imprint",
    "w:noProof",
    "w:snapToGrid",
    "w:vanish",
    "w:webHidden",
    "w:color",
    "w:spacing",
    "w:w",
    "w:kern",
    "w:position",
    "w:sz",
    "w:szCs",
    "w:highlight",
    "w:u",
    "w:effect",
    "w:bdr",
    "w:shd",
    "w:fitText",
    "w:vertAlign",
    "w:rtl",
    "w:cs",
    "w:em",
    "w:lang",
    "w:eastAsianLayout",
    "w:specVanish",
    "w:oMath"};

/// Those of a `w:ind` that state the left indent.
constexpr std::array<const char *, 4> left_attributes{
    "w:left", "w:leftChars", "w:start", "w:startChars"};
/// Those of a `w:ind` that indent the first line ([ECMA-376] 17.3.1.12).
constexpr std::array<const char *, 4> first_line_attributes{
    "w:firstLine", "w:firstLineChars", "w:hanging", "w:hangingChars"};

/// [ECMA-376] 17.3.1.26 `CT_PPr`: a sequence, as `CT_RPr` is.
constexpr std::array<std::string_view, 36> paragraph_property_order{
    "w:pStyle",
    "w:keepNext",
    "w:keepLines",
    "w:pageBreakBefore",
    "w:framePr",
    "w:widowControl",
    "w:numPr",
    "w:suppressLineNumbers",
    "w:pBdr",
    "w:shd",
    "w:tabs",
    "w:suppressAutoHyphens",
    "w:kinsoku",
    "w:wordWrap",
    "w:overflowPunct",
    "w:topLinePunct",
    "w:autoSpaceDE",
    "w:autoSpaceDN",
    "w:bidi",
    "w:adjustRightInd",
    "w:snapToGrid",
    "w:spacing",
    "w:ind",
    "w:contextualSpacing",
    "w:mirrorIndents",
    "w:suppressOverlap",
    "w:jc",
    "w:textDirection",
    "w:textAlignment",
    "w:textboxTightWrap",
    "w:outlineLvl",
    "w:divId",
    "w:cnfStyle",
    "w:rPr",
    "w:sectPr",
    "w:pPrChange"};

/// The `z-index` in the `style` of a vml shape ([ECMA-376] part 4, 19.1.2.19),
/// zero where it states none or lies behind the text.
std::uint64_t vml_z_index(const std::string_view style) {
  constexpr std::string_view name = "z-index:";
  const std::size_t at = style.find(name);
  std::uint32_t result = 0;
  if (at != std::string_view::npos) {
    const std::string_view value = style.substr(at + name.size());
    std::from_chars(value.data(), value.data() + value.size(), result);
  }
  return result;
}

/// [ECMA-376] 17.18.44 `ST_Jc`; justified is `both`.
const char *jc_value(const TextAlign align) {
  switch (align) {
  case TextAlign::left:
    return "left";
  case TextAlign::right:
    return "right";
  case TextAlign::center:
    return "center";
  case TextAlign::justify:
    return "both";
  case TextAlign::start:
    return "start";
  case TextAlign::end:
    return "end";
  }
  return "start";
}

/// Replaces @p name whole at its place in the sequence, since a stale
/// `w:themeColor` would win over a new `w:val`.
pugi::xml_node set_run_property(pugi::xml_node properties, const char *name) {
  properties.remove_child(name);
  return xml::insert_in_sequence(properties, name, run_property_order);
}

/// Writes the set fields of @p style into a `w:rPr`, the complex-script
/// twins beside their siblings.
void write_run_properties(pugi::xml_node properties, const TextStyle &style) {
  const auto toggle = [&](const char *name, const bool on) {
    pugi::xml_node node = set_run_property(properties, name);
    if (!on) {
      node.append_attribute("w:val").set_value("0");
    }
  };
  const auto value = [&](const char *name, const std::string &val) {
    set_run_property(properties, name)
        .append_attribute("w:val")
        .set_value(val.c_str());
  };

  if (style.font_name.has_value()) {
    // the theme attributes would win over the names
    pugi::xml_node fonts = properties.child("w:rFonts");
    if (!fonts) {
      fonts =
          xml::insert_in_sequence(properties, "w:rFonts", run_property_order);
    }
    for (const char *name : {"w:ascii", "w:hAnsi"}) {
      xml::set_attribute(fonts, name, style.font_name->c_str());
    }
    fonts.remove_attribute("w:asciiTheme");
    fonts.remove_attribute("w:hAnsiTheme");
  }
  if (style.font_weight.has_value()) {
    const bool bold = *style.font_weight == FontWeight::bold;
    toggle("w:b", bold);
    toggle("w:bCs", bold);
  }
  if (style.font_style.has_value()) {
    const bool italic = *style.font_style == FontStyle::italic;
    toggle("w:i", italic);
    toggle("w:iCs", italic);
  }
  if (style.font_line_through.has_value()) {
    toggle("w:strike", *style.font_line_through);
    // a double strike beside it would still draw
    properties.remove_child("w:dstrike");
  }
  if (style.font_color.has_value()) {
    value("w:color",
          style.font_color->alpha == 0 ? "auto" : hex_color(*style.font_color));
  }
  if (style.font_size.has_value()) {
    const std::string half_points = std::to_string(
        std::lround(style.font_size->magnitude_in(KnownUnit::point) * 2.0));
    value("w:sz", half_points);
    value("w:szCs", half_points);
  }
  if (style.background_color.has_value()) {
    // a highlight paints over a shading, so only one of the two stays
    const Color &color = *style.background_color;
    const std::optional<std::string_view> name =
        color.alpha == 0 ? std::optional<std::string_view>("none")
                         : highlight_name(color);
    if (name.has_value()) {
      value("w:highlight", std::string(*name));
      properties.remove_child("w:shd");
    } else {
      pugi::xml_node shading = set_run_property(properties, "w:shd");
      shading.append_attribute("w:val").set_value("clear");
      shading.append_attribute("w:color").set_value("auto");
      shading.append_attribute("w:fill").set_value(hex_color(color).c_str());
      properties.remove_child("w:highlight");
    }
  }
  if (style.font_underline.has_value()) {
    value("w:u", *style.font_underline ? "single" : "none");
  }
  if (style.font_position.has_value()) {
    value("w:vertAlign",
          *style.font_position == FontPosition::super ? "superscript"
          : *style.font_position == FontPosition::sub ? "subscript"
                                                      : "baseline");
  }
}
using xml::NodeSpan;

class ElementAdapter final : public AdapterBase {
public:
  ElementAdapter(Document &document, ElementRegistry &registry)
      : AdapterBase(registry), m_document(&document) {}

  [[nodiscard]] bool
  element_is_editable(const ElementIdentifier element_id) const override {
    // the master page and a blank header or footer have no node
    const pugi::xml_node node = get_node(element_id);
    return node && !m_document->is_marginal(node) &&
           !has_ancestor_or_self(node, "w:fldSimple");
  }

  [[nodiscard]] PageLayout text_root_page_layout(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->page_layout();
  }
  [[nodiscard]] ElementIdentifier text_root_first_master_page(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->master_page().id;
  }

  [[nodiscard]] PageLayout master_page_page_layout(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->page_layout();
  }
  [[nodiscard]] ElementIdentifier master_page_header(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->master_page().header;
  }
  [[nodiscard]] ElementIdentifier master_page_footer(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->master_page().footer;
  }
  [[nodiscard]] ElementIdentifier master_page_first_header(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->master_page().first_header;
  }
  [[nodiscard]] ElementIdentifier master_page_first_footer(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->master_page().first_footer;
  }
  [[nodiscard]] ElementIdentifier master_page_next(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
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
    // [ECMA-376] 17.6.18: the last paragraph of a section holds it
    get_node(element_id).child("w:pPr").remove_child("w:sectPr");
    // each `w:p` with a `w:numPr` is an item, and the copy kept it
    if (const ElementIdentifier item_id = element_parent(element_id);
        element_type(item_id) == ElementType::list_item) {
      static_cast<void>(editor.split(item_id, element_id));
      renumber_lists_();
    }
    return next_id;
  }

  void paragraph_merge_next(const ElementIdentifier element_id) override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.next_across_lists(element_id);
    if (next_id == null_element_id ||
        element_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("no paragraph follows the one to merge into");
    }
    const pugi::xml_node next = get_node(next_id);
    editor.merge(element_id, next_id);
    take_section_(get_node(element_id), next);
    renumber_lists_();
  }

  void paragraph_unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) override {
    TreeEditor(*m_registry)
        .unmerge(element_id, after_id, next_id,
                 [this](const ElementIdentifier id) {
                   return !element_is_editable(id);
                 });
    return_section_(get_node(element_id), get_node(next_id));
    renumber_lists_();
  }

  [[nodiscard]] ElementIdentifier
  paragraph_insert_after(const ElementIdentifier element_id) override {
    const ElementIdentifier new_id =
        TreeEditor(*m_registry).insert_sibling_after(element_id);
    get_node(new_id).child("w:pPr").remove_child("w:sectPr");
    return new_id;
  }

  /// A `wps:wsp` in a `wp:anchor` over the text ([ECMA-376] 20.4.2.3,
  /// [MS-ODRAWXML] 2.8), wrapped as Word wraps what it added after 2007.
  [[nodiscard]] ElementIdentifier
  paragraph_insert_stroke(const ElementIdentifier element_id,
                          const abstract::NewStroke &stroke) override {
    require_main_part_(element_id);
    const std::uint64_t id = next_drawing_id_();
    const std::uint32_t height = next_drawing_height_();
    const std::int64_t indent = column_indent_(element_id);

    pugi::xml_node paragraph = get_node(element_id);
    // past the drawings that lead the paragraph, to lie over them
    ElementIdentifier last_id = null_element_id;
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id && holds_only_drawings_(id);
         id = element_next_sibling(id)) {
      last_id = id;
    }
    const pugi::xml_node before = last_id == null_element_id
                                      ? paragraph.child("w:pPr")
                                      : get_node(last_id);
    pugi::xml_node run = before ? paragraph.insert_child_after("w:r", before)
                                : paragraph.prepend_child("w:r");
    pugi::xml_node content = run.append_child("mc:AlternateContent");
    for (const auto &[name, uri] :
         {std::pair{"xmlns:mc", "http://schemas.openxmlformats.org/"
                                "markup-compatibility/2006"},
          std::pair{"xmlns:wps", "http://schemas.microsoft.com/office/word/"
                                 "2010/wordprocessingShape"},
          std::pair{"xmlns:wp", "http://schemas.openxmlformats.org/drawingml/"
                                "2006/wordprocessingDrawing"},
          std::pair{"xmlns:a", "http://schemas.openxmlformats.org/drawingml/"
                               "2006/main"}}) {
      content.append_attribute(name).set_value(uri);
    }
    pugi::xml_node choice = content.append_child("mc:Choice");
    choice.append_attribute("Requires").set_value("wps");
    pugi::xml_node anchor =
        choice.append_child("w:drawing").append_child("wp:anchor");
    for (const char *name : {"distT", "distB", "distL", "distR", "simplePos",
                             "behindDoc", "locked"}) {
      anchor.append_attribute(name).set_value("0");
    }
    anchor.append_attribute("layoutInCell").set_value("1");
    anchor.append_attribute("allowOverlap").set_value("1");
    anchor.append_attribute("relativeHeight").set_value(height);

    const StrokeOutline outline = stroke_outline(stroke.points, emus_per_point);
    pugi::xml_node origin = anchor.append_child("wp:simplePos");
    origin.append_attribute("x").set_value("0");
    origin.append_attribute("y").set_value("0");
    for (const auto &[name, from, offset] :
         {std::tuple{"wp:positionH", "column", outline.x + indent},
          // from the paragraph it would count the space above it too
          std::tuple{"wp:positionV", "line", outline.y}}) {
      pugi::xml_node position = anchor.append_child(name);
      position.append_attribute("relativeFrom").set_value(from);
      position.append_child("wp:posOffset").text().set(offset);
    }
    pugi::xml_node extent = anchor.append_child("wp:extent");
    extent.append_attribute("cx").set_value(outline.width);
    extent.append_attribute("cy").set_value(outline.height);
    anchor.append_child("wp:wrapNone");
    pugi::xml_node names = anchor.append_child("wp:docPr");
    names.append_attribute("id").set_value(id);
    names.append_attribute("name").set_value(
        ("Freeform " + std::to_string(id)).c_str());
    pugi::xml_node data =
        anchor.append_child("a:graphic").append_child("a:graphicData");
    data.append_attribute("uri").set_value(
        content.attribute("xmlns:wps").value());
    pugi::xml_node shape = data.append_child("wps:wsp");
    shape.append_child("wps:cNvSpPr");
    pugi::xml_node shape_properties = shape.append_child("wps:spPr");
    write_transform(shape_properties, 0, 0, outline.width, outline.height);
    write_stroke(shape_properties, outline, stroke);
    shape.append_child("wps:bodyPr");

    const auto &[run_id, unused] =
        m_registry->create_element(ElementType::span, run);
    if (last_id == null_element_id) {
      m_registry->prepend_child(element_id, run_id);
    } else {
      m_registry->insert_sibling_after(last_id, run_id);
    }
    const ElementIdentifier frame =
        parse_tree(*m_registry, m_document->numbering_registry(), content);
    m_registry->append_child(run_id, frame);
    return frame;
  }

  /// A `w:tbl` as wide as the text, single borders all round and inside,
  /// its grid of one width, each cell holding an empty `w:p` ([ECMA-376]
  /// 17.4.38).
  [[nodiscard]] ElementIdentifier
  paragraph_insert_table_before(const ElementIdentifier element_id,
                                const std::uint32_t rows,
                                const std::uint32_t columns) override {
    // twentieths of a point
    const auto twips = [](const double cm) {
      return std::to_string(std::lround(cm / 2.54 * 1440));
    };
    const double width =
        util::document::text_width_cm(m_document->page_layout());
    const std::string column_width = twips(width / columns);

    pugi::xml_node paragraph = get_node(element_id);
    pugi::xml_node table =
        paragraph.parent().insert_child_before("w:tbl", paragraph);
    pugi::xml_node properties = table.append_child("w:tblPr");
    pugi::xml_node table_width = properties.append_child("w:tblW");
    table_width.append_attribute("w:w").set_value(twips(width).c_str());
    table_width.append_attribute("w:type").set_value("dxa");
    pugi::xml_node borders = properties.append_child("w:tblBorders");
    for (const char *side :
         {"w:top", "w:left", "w:bottom", "w:right", "w:insideH", "w:insideV"}) {
      pugi::xml_node border = borders.append_child(side);
      border.append_attribute("w:val").set_value("single");
      border.append_attribute("w:sz").set_value("4");
      border.append_attribute("w:space").set_value("0");
      border.append_attribute("w:color").set_value("000000");
    }
    pugi::xml_node grid = table.append_child("w:tblGrid");
    for (std::uint32_t column = 0; column < columns; ++column) {
      grid.append_child("w:gridCol")
          .append_attribute("w:w")
          .set_value(column_width.c_str());
    }
    for (std::uint32_t row = 0; row < rows; ++row) {
      pugi::xml_node cells = table.append_child("w:tr");
      for (std::uint32_t column = 0; column < columns; ++column) {
        pugi::xml_node cell = cells.append_child("w:tc");
        pugi::xml_node cell_width =
            cell.append_child("w:tcPr").append_child("w:tcW");
        cell_width.append_attribute("w:w").set_value(column_width.c_str());
        cell_width.append_attribute("w:type").set_value("dxa");
        cell.append_child("w:p");
      }
    }

    const ElementIdentifier table_id =
        parse_tree(*m_registry, m_document->numbering_registry(), table);
    m_registry->insert_sibling_before(element_id, table_id);
    return table_id;
  }

  [[nodiscard]] std::optional<ParagraphList>
  paragraph_list(const ElementIdentifier element_id) const override {
    if (element_type(element_parent(element_id)) != ElementType::list_item) {
      return std::nullopt;
    }
    const pugi::xml_node node = get_node(element_id);
    std::string num_id = list_num_id(node);
    const std::uint32_t level = list_level(node);
    return ParagraphList(kind_of_(num_id, level), level)
        .with_style(std::move(num_id));
  }

  void paragraph_set_list(const ElementIdentifier element_id,
                          const std::optional<ParagraphList> &list) override {
    if (element_type(element_id) != ElementType::paragraph) {
      throw std::invalid_argument("only a paragraph is a list item");
    }
    const std::int64_t indent = column_indent_(element_id);
    pugi::xml_node node = get_node(element_id);
    if (!list.has_value()) {
      node.child("w:pPr").remove_child("w:numPr");
    } else {
      // [ECMA-376] 17.9.3: nine levels
      if (list->level() >= 9) {
        throw UnsupportedOperation();
      }
      const std::string num_id = num_id_for_(element_id, *list);
      if (list->level() > 0) {
        const pugi::xml_node before = paragraph_before_(node);
        if (!is_list_paragraph(before) ||
            !m_document->numbering_registry().shares_numbering(
                list_num_id(before), num_id) ||
            list_level(before) + 1 < list->level()) {
          throw UnsupportedOperation();
        }
      }
      pugi::xml_node properties = node.child("w:pPr");
      if (!properties) {
        properties = node.prepend_child("w:pPr");
      }
      properties.remove_child("w:numPr");
      pugi::xml_node numbering = xml::insert_in_sequence(
          properties, "w:numPr", paragraph_property_order);
      numbering.append_child("w:ilvl").append_attribute("w:val").set_value(
          list->level());
      numbering.append_child("w:numId").append_attribute("w:val").set_value(
          num_id.c_str());
    }
    move_drawings_(element_id, column_indent_(element_id) - indent);
    relist_(element_id);
    renumber_lists_();
  }

  [[nodiscard]] std::optional<std::uint32_t>
  paragraph_list_start(const ElementIdentifier element_id) const override {
    const std::optional<ListCount> &count =
        m_registry->list_marker(element_parent(element_id)).count;
    return count.has_value() && count->restarts() &&
                   count->definition().format() != ListNumberFormat::none &&
                   count->definition().format() != ListNumberFormat::bullet
               ? std::optional(count->definition().start())
               : std::nullopt;
  }

  void
  paragraph_set_list_start(const ElementIdentifier element_id,
                           const std::optional<std::uint32_t> start) override {
    const pugi::xml_node node = get_node(element_id);
    const std::string num_id = list_num_id(node);
    if (list_level(node) > 0 || kind_of_(num_id, 0) != ListType::ordered) {
      throw UnsupportedOperation();
    }
    std::string to;
    if (start.has_value()) {
      to = m_document->restart_numbering(num_id, *start);
    } else if (paragraph_list_start(element_id).has_value()) {
      to = numbered_before_(node);
    }
    if (to.empty()) {
      return;
    }
    // the paragraph and every one after it that counts with it
    bool after = false;
    for (const pugi::xpath_node each :
         node.root().select_nodes("//w:p[w:pPr/w:numPr]")) {
      after = after || each.node() == node;
      if (after && list_num_id(each.node()) == num_id) {
        each.node()
            .child("w:pPr")
            .child("w:numPr")
            .child("w:numId")
            .attribute("w:val")
            .set_value(to.c_str());
      }
    }
    relist_(element_id);
    renumber_lists_();
  }

  void paragraph_set_list_label(const ElementIdentifier element_id,
                                const ListLabel &label) override {
    const pugi::xml_node node = get_node(element_id);
    m_document->set_numbering_label(list_num_id(node), list_level(node), label);
    renumber_lists_();
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).paragraph_style;
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  [[nodiscard]] std::optional<Measure> paragraph_unshown_first_line(
      const ElementIdentifier element_id) const override {
    const pugi::xml_node indent =
        get_node(element_id).child("w:pPr").child("w:ind");
    // [ECMA-376] 17.3.1.12: `w:hanging` wins
    if (const std::optional<Measure> hanging =
            read_twips_attribute(indent.attribute("w:hanging"));
        hanging.has_value()) {
      return Measure(-hanging->magnitude(), hanging->unit());
    }
    return read_twips_attribute(indent.attribute("w:firstLine"));
  }
  void paragraph_set_style(const ElementIdentifier element_id,
                           const ParagraphStyle &style) override {
    const std::int64_t column_indent = column_indent_(element_id);
    pugi::xml_node node = get_node(element_id);
    pugi::xml_node properties = node.child("w:pPr");
    if (!properties) {
      properties = node.prepend_child("w:pPr");
    }
    const auto property = [&properties](const char *name) {
      const pugi::xml_node existing = properties.child(name);
      return existing ? existing
                      : xml::insert_in_sequence(properties, name,
                                                paragraph_property_order);
    };
    if (style.text_align.has_value()) {
      xml::set_attribute(property("w:jc"), "w:val",
                         jc_value(*style.text_align));
    }
    if (style.margin.left.has_value()) {
      pugi::xml_node indent = property("w:ind");
      // [ECMA-376] 17.3.1.12: each of these would win over `w:left`
      for (const char *name : {"w:start", "w:startChars", "w:leftChars"}) {
        indent.remove_attribute(name);
      }
      const std::int64_t twips =
          std::llround(style.margin.left->magnitude_in(KnownUnit::point) * 20);
      xml::set_attribute(indent, "w:left", std::to_string(twips).c_str());
    }
    if (style.text_indent.has_value()) {
      pugi::xml_node indent = property("w:ind");
      for (const char *name : first_line_attributes) {
        indent.remove_attribute(name);
      }
      const std::int64_t twips =
          std::llround(style.text_indent->magnitude_in(KnownUnit::point) * 20);
      xml::set_attribute(indent, twips < 0 ? "w:hanging" : "w:firstLine",
                         std::to_string(std::abs(twips)).c_str());
    }
    move_drawings_(element_id, column_indent_(element_id) - column_indent);
  }
  void paragraph_remove_indents(const ElementIdentifier element_id,
                                const bool left,
                                const bool first_line) override {
    const std::int64_t column_indent = column_indent_(element_id);
    pugi::xml_node properties = get_node(element_id).child("w:pPr");
    pugi::xml_node indent = properties.child("w:ind");
    if (left) {
      for (const char *name : left_attributes) {
        indent.remove_attribute(name);
      }
    }
    if (first_line) {
      for (const char *name : first_line_attributes) {
        indent.remove_attribute(name);
      }
    }
    if (!indent.first_attribute()) {
      properties.remove_child(indent);
    }
    move_drawings_(element_id, column_indent_(element_id) - column_indent);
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
    const pugi::xml_node last = text_element.last;

    std::string result;
    for (pugi::xml_node node = first; node != last.next_sibling();
         node = node.next_sibling()) {
      result += get_text(node);
    }
    return result;
  }
  void text_set_content(const ElementIdentifier element_id,
                        const std::string &text) override {
    ElementRegistry::Element &element = m_registry->element_at(element_id);
    ElementRegistry::Text &text_element =
        m_registry->text_element_at(element_id);

    const NodeSpan old_span{element.node, text_element.last};
    pugi::xml_node parent = old_span.first.parent();
    const NodeSpan new_span =
        write_text_nodes(parent, old_span.first, text, "w");

    element.node = new_span.first;
    text_element.last = new_span.last;

    xml::remove_nodes(old_span);
  }

  [[nodiscard]] ElementIdentifier
  text_insert(const ElementIdentifier element_id, const Placement where,
              const std::string &text) override {
    const ElementRegistry::Text &anchor =
        m_registry->text_element_at(element_id);
    const pugi::xml_node first = get_node(element_id);
    pugi::xml_node parent = first.parent();
    // a run beside this one in the same `w:r` carries the same `w:rPr`
    const pugi::xml_node before =
        where == Placement::after ? anchor.last.next_sibling() : first;

    const NodeSpan span = write_text_nodes(parent, before, text, "w");
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, new_id);
    } else {
      m_registry->insert_sibling_before(element_id, new_id);
    }
    return new_id;
  }

  /// [ECMA-376] 17.3.3.1: a `w:br` in the run's `w:r`.
  [[nodiscard]] ElementIdentifier
  text_insert_line_break(const ElementIdentifier element_id,
                         const Placement where) override {
    return TreeEditor(*m_registry)
        .insert_beside(element_id, where, "w:br", ElementType::line_break);
  }

  [[nodiscard]] ElementIdentifier
  element_append_line_break(const ElementIdentifier element_id) override {
    const ElementIdentifier run_id = append_run_(element_id);
    const auto &[new_id, unused] = m_registry->create_element(
        ElementType::line_break, get_node(run_id).append_child("w:br"));
    m_registry->append_child(run_id, new_id);
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  text_insert_image(const ElementIdentifier element_id, const Placement where,
                    const abstract::NewImage &image) override {
    require_main_part_(element_id);
    const pugi::xml_node anchor = get_node(element_id);
    pugi::xml_node run = anchor.parent();
    const pugi::xml_node drawing =
        where == Placement::after
            ? run.insert_child_after(
                  "w:drawing", m_registry->text_element_at(element_id).last)
            : run.insert_child_before("w:drawing", anchor);
    const ElementIdentifier frame_id = write_drawing_(drawing, image);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, frame_id);
    } else {
      m_registry->insert_sibling_before(element_id, frame_id);
    }
    return frame_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_image(const ElementIdentifier element_id,
                       const abstract::NewImage &image) override {
    require_main_part_(element_id);
    const ElementIdentifier run_id = append_run_(element_id);
    const ElementIdentifier frame_id =
        write_drawing_(get_node(run_id).append_child("w:drawing"), image);
    m_registry->append_child(run_id, frame_id);
    return frame_id;
  }

  [[nodiscard]] ElementIdentifier
  text_insert_annotation(const ElementIdentifier element_id,
                         const Placement where,
                         const abstract::NewAnnotation &annotation) override {
    require_main_part_(element_id);
    const pugi::xml_node anchor = get_node(element_id);
    pugi::xml_node run = anchor.parent();
    const pugi::xml_node reference =
        where == Placement::after
            ? run.insert_child_after(
                  "w:commentReference",
                  m_registry->text_element_at(element_id).last)
            : run.insert_child_before("w:commentReference", anchor);
    const ElementIdentifier annotation_id =
        write_comment_reference_(reference, annotation);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, annotation_id);
    } else {
      m_registry->insert_sibling_before(element_id, annotation_id);
    }
    return annotation_id;
  }

  [[nodiscard]] ElementIdentifier element_append_annotation(
      const ElementIdentifier element_id,
      const abstract::NewAnnotation &annotation) override {
    require_main_part_(element_id);
    const ElementIdentifier run_id = append_run_(element_id);
    const ElementIdentifier annotation_id = write_comment_reference_(
        get_node(run_id).append_child("w:commentReference"), annotation);
    m_registry->append_child(run_id, annotation_id);
    return annotation_id;
  }

  /// A picture and a comment are of the main part: a comment's text sits in
  /// another, whose relationships are not written, and holds no comment.
  void require_main_part_(const ElementIdentifier element_id) const {
    if (get_node(element_id).root() !=
        get_node(m_document->root_element()).root()) {
      throw UnsupportedOperation();
    }
  }

  /// Points @p reference at a new comment holding @p annotation, and parses
  /// it.
  [[nodiscard]] ElementIdentifier
  write_comment_reference_(pugi::xml_node reference,
                           const abstract::NewAnnotation &annotation) {
    reference.append_attribute("w:id").set_value(
        m_document->add_comment(annotation).c_str());
    return parse_tree(*m_registry, m_document->numbering_registry(), reference);
  }

  [[nodiscard]] ElementIdentifier
  element_append_text(const ElementIdentifier element_id,
                      const std::string &text) override {
    const ElementIdentifier run_id = append_run_(element_id);
    const NodeSpan span = write_text_nodes(get_node(run_id), {}, text, "w");
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    m_registry->append_child(run_id, new_id);
    return new_id;
  }

  void element_remove(const ElementIdentifier element_id) override {
    TreeEditor(*m_registry).remove(element_id);
  }

  ElementIdentifier
  element_restore(const ElementIdentifier element_id) override {
    return TreeEditor(*m_registry).restore(element_id);
  }

  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  /// Cuts the `w:r` around the run, each part keeping the `w:rPr`, and
  /// writes into the part that holds the run.
  void text_set_style(const ElementIdentifier element_id,
                      const TextStyle &style) override {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id ||
        element_type(parent_id) != ElementType::span) {
      throw std::invalid_argument("the run sits in no w:r");
    }
    const ElementIdentifier run_id =
        TreeEditor(*m_registry).isolate(element_id);
    pugi::xml_node run_node = get_node(run_id);
    pugi::xml_node properties = run_node.child("w:rPr");
    if (!properties) {
      properties = run_node.prepend_child("w:rPr");
    }
    write_run_properties(properties, style);
    // Word draws a run that says automatic black, also in a link
    if (style.font_color.has_value() && style.font_color->alpha == 0 &&
        is_in_link(run_id)) {
      properties.remove_child("w:color");
    }
  }

  [[nodiscard]] std::string
  link_href(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute anchor = node.attribute("w:anchor"); anchor) {
      return std::string("#") + anchor.value();
    }
    if (const pugi::xml_attribute ref = node.attribute("r:id"); ref) {
      const Relations &relations = m_document->part_relations(node);
      if (const auto rel = relations.find(ref.value());
          rel != std::end(relations)) {
        return rel->second;
      }
    }
    return "";
  }

  [[nodiscard]] std::string
  bookmark_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("w:name").value();
  }

  [[nodiscard]] std::optional<std::string>
  annotation_author(const ElementIdentifier element_id) const override {
    return comment_attribute_(element_id, "w:author");
  }
  [[nodiscard]] std::optional<std::string>
  annotation_date(const ElementIdentifier element_id) const override {
    return comment_attribute_(element_id, "w:date");
  }

  [[nodiscard]] std::optional<std::string>
  comment_attribute_(const ElementIdentifier element_id,
                     const char *name) const {
    if (const pugi::xml_attribute attribute =
            m_registry->comment(get_node(element_id).attribute("w:id").value())
                .attribute(name)) {
      return attribute.value();
    }
    return std::nullopt;
  }

  [[nodiscard]] TextStyle
  list_item_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ListType
  list_type(const ElementIdentifier element_id) const override {
    return m_registry->list_type(element_id);
  }

  [[nodiscard]] std::optional<ListDefinition>
  list_definition(const ElementIdentifier element_id) const override {
    std::string num_id = list_num_id(get_node(element_id));
    const NumberingRegistry &numbering = m_document->numbering_registry();
    // [ECMA-376] 17.9.3: nine levels
    std::vector<ListLevel> levels;
    levels.reserve(9);
    for (std::uint32_t level = 0; level < 9; ++level) {
      levels.push_back(numbering.level(num_id, level));
    }
    ListDefinition result(num_id, std::move(levels));
    if (numbers_headings_(get_node(element_id))) {
      result = result.of_headings();
    }
    if (const std::optional<Measure> indent = m_document->list_indent(num_id);
        indent.has_value()) {
      result = result.with_indent(*indent);
    }
    // a label changes the abstract numbering, which other `w:numId`s share
    if (const std::string_view abstract_id =
            numbering.abstract_numbering(num_id)
                .attribute("w:abstractNumId")
                .value();
        !abstract_id.empty()) {
      return result.with_family("w:abstractNum " + std::string(abstract_id));
    }
    return result;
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
    result.columns = static_cast<std::uint32_t>(
        std::ranges::distance(node.child("w:tblGrid").children("w:gridCol")));
    result.rows = static_cast<std::uint32_t>(
        std::ranges::distance(node.children("w:tr")));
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
    const pugi::xml_node node = get_node(element_id);
    return m_document->style_registry().partial_table_style(node).table_style;
  }

  /// A new row copies the merges across of the row at @p row (or the last);
  /// where a merge down continues past the new rows' place they continue it.
  void table_insert_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    std::vector<pugi::xml_node> rows = table_rows_(element_id);
    const std::uint32_t template_row =
        row < rows.size() ? row : rows.size() - 1;
    const pugi::xml_node like = rows[template_row];
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    pugi::xml_node last = rows.back();
    for (std::uint32_t k = 0; k < count; ++k) {
      pugi::xml_node node =
          row < rows.size()
              ? like.parent().insert_child_before("w:tr", rows[row])
              : last.parent().insert_child_after("w:tr", last);
      last = node;
      if (const pugi::xml_node properties = like.child("w:trPr")) {
        node.append_copy(properties);
      }
      for (const pugi::xml_node cell : like.children("w:tc")) {
        const bool continues =
            row < rows.size() &&
            is_merge_continuation(cell.child("w:tcPr").child("w:vMerge"));
        write_cell_(node.append_child("w:tc"), cell, continues, {});
      }
      const ElementIdentifier new_id =
          parse_tree(*m_registry, m_document->numbering_registry(), node);
      if (row < rows.size()) {
        m_registry->insert_sibling_before(row_ids[row], new_id);
      } else {
        m_registry->append_child(element_id, new_id);
      }
    }
  }

  /// @throws UnsupportedOperation where a merge down starts in the rows and
  /// continues past them.
  void table_delete_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    std::vector<pugi::xml_node> rows = table_rows_(element_id);
    if (row + count < rows.size()) {
      for (const pugi::xml_node cell : rows[row + count].children("w:tc")) {
        if (!is_merge_continuation(cell.child("w:tcPr").child("w:vMerge"))) {
          continue;
        }
        const std::uint32_t grid_column = get_grid_column(cell);
        for (std::uint32_t r = row; r < row + count; ++r) {
          if (!is_merge_continuation(
                  get_cell_at_grid_column(rows[r], grid_column)
                      .child("w:tcPr")
                      .child("w:vMerge"))) {
            throw UnsupportedOperation();
          }
        }
      }
    }
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    for (std::uint32_t r = row; r < row + count; ++r) {
      xml::TreeEditor(*m_registry).discard(row_ids[r]);
    }
  }

  /// New columns as wide as the grid column at @p column (or the last); a
  /// cell spanning across their place spans them too.
  void table_insert_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    std::vector<pugi::xml_node> rows = table_rows_(element_id);
    pugi::xml_node grid = get_node(element_id).child("w:tblGrid");
    std::vector<pugi::xml_node> columns;
    for (const pugi::xml_node node : grid.children("w:gridCol")) {
      columns.push_back(node);
    }
    const std::uint32_t template_column =
        column < columns.size() ? column : columns.size() - 1;
    const std::string width = columns[template_column].attribute("w:w").value();

    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    for (std::uint32_t r = 0; r < rows.size(); ++r) {
      pugi::xml_node like;
      pugi::xml_node before;
      for (const pugi::xml_node cell : rows[r].children("w:tc")) {
        const std::uint32_t start = get_grid_column(cell);
        const std::uint32_t end = start + grid_span_(cell);
        if (start <= template_column && template_column < end) {
          like = cell;
        }
        if (start == column) {
          before = cell;
        }
        if (start < column && column < end) {
          set_grid_span_(cell, grid_span_(cell) + count);
          like = {};
          break;
        }
      }
      if (!like) {
        continue;
      }
      const std::vector<ElementIdentifier> cell_ids = children_of_(row_ids[r]);
      std::uint32_t index = 0;
      for (pugi::xml_node cell = rows[r].child("w:tc"); cell && cell != before;
           cell = cell.next_sibling("w:tc")) {
        ++index;
      }
      for (std::uint32_t k = 0; k < count; ++k) {
        pugi::xml_node node = before
                                  ? rows[r].insert_child_before("w:tc", before)
                                  : rows[r].append_child("w:tc");
        write_cell_(node, like, false, width);
        const ElementIdentifier new_id =
            parse_tree(*m_registry, m_document->numbering_registry(), node);
        if (before) {
          m_registry->insert_sibling_before(cell_ids[index], new_id);
        } else {
          m_registry->append_child(row_ids[r], new_id);
        }
      }
    }
    for (std::uint32_t k = 0; k < count; ++k) {
      pugi::xml_node node =
          column < columns.size()
              ? grid.insert_child_before("w:gridCol", columns[column])
              : grid.append_child("w:gridCol");
      node.append_attribute("w:w").set_value(width.c_str());
    }
    relink_columns_(element_id, column, count, true);
  }

  /// @throws UnsupportedOperation where a cell starts among the columns and
  /// spans past them.
  void table_delete_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    std::vector<pugi::xml_node> rows = table_rows_(element_id);
    const std::uint32_t end = column + count;
    for (const pugi::xml_node row : rows) {
      for (const pugi::xml_node cell : row.children("w:tc")) {
        const std::uint32_t start = get_grid_column(cell);
        if (start >= column && start < end && start + grid_span_(cell) > end) {
          throw UnsupportedOperation();
        }
      }
    }
    const std::vector<ElementIdentifier> row_ids = children_of_(element_id);
    for (std::uint32_t r = 0; r < rows.size(); ++r) {
      const std::vector<ElementIdentifier> cell_ids = children_of_(row_ids[r]);
      std::uint32_t index = 0;
      std::uint32_t start = 0;
      std::vector<std::pair<pugi::xml_node, ElementIdentifier>> gone;
      for (pugi::xml_node cell : rows[r].children("w:tc")) {
        const std::uint32_t span = grid_span_(cell);
        const std::uint32_t stop = start + span;
        if (start >= column && stop <= end) {
          gone.emplace_back(cell, cell_ids[index]);
        } else if (start < column && stop > column) {
          set_grid_span_(cell, span - (std::min(stop, end) - column));
        }
        start = stop;
        ++index;
      }
      for (const auto &[cell, id] : gone) {
        xml::TreeEditor(*m_registry).discard(id);
      }
    }
    pugi::xml_node grid = get_node(element_id).child("w:tblGrid");
    std::uint32_t at = 0;
    for (pugi::xml_node node = grid.child("w:gridCol"); node;) {
      const pugi::xml_node next = node.next_sibling("w:gridCol");
      if (at >= column && at < end) {
        grid.remove_child(node);
      }
      ++at;
      node = next;
    }
    relink_columns_(element_id, column, count, false);
  }

  [[nodiscard]] TableColumnStyle
  table_column_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    TableColumnStyle result;
    if (const std::optional<Measure> width =
            read_twips_attribute(node.attribute("w:w"));
        width.has_value()) {
      result.width = width;
    }
    return result;
  }

  [[nodiscard]] TableRowStyle
  table_row_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return m_document->style_registry()
        .partial_table_row_style(node)
        .table_row_style;
  }

  [[nodiscard]] bool
  table_cell_is_covered(const ElementIdentifier element_id) const override {
    return is_merge_continuation(
        get_node(element_id).child("w:tcPr").child("w:vMerge"));
  }
  [[nodiscard]] TableDimensions
  table_cell_span(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    const pugi::xml_node properties = node.child("w:tcPr");

    TableDimensions result{1, 1};
    result.columns =
        properties.child("w:gridSpan").attribute("w:val").as_uint(1);

    if (const pugi::xml_node merge = properties.child("w:vMerge");
        merge && !is_merge_continuation(merge)) {
      const std::uint32_t grid_column = get_grid_column(node);
      for (pugi::xml_node row_node = node.parent().next_sibling("w:tr");
           row_node; row_node = row_node.next_sibling("w:tr")) {
        const pugi::xml_node cell_node =
            get_cell_at_grid_column(row_node, grid_column);
        if (!is_merge_continuation(
                cell_node.child("w:tcPr").child("w:vMerge"))) {
          break;
        }
        ++result.rows;
      }
    }

    return result;
  }
  [[nodiscard]] ValueType table_cell_value_type(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return ValueType::string;
  }
  [[nodiscard]] TableCellStyle
  table_cell_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    const StyleRegistry &styles = m_document->style_registry();

    TableCellStyle result =
        styles.partial_table_cell_style(node).table_cell_style;
    result.border = table_cell_border(
        node, get_cell_above(node),
        styles.partial_table_style(node.parent().parent()).table_style,
        table_cell_span(element_id).rows);
    return result;
  }

  [[nodiscard]] AnchorType
  frame_anchor_type(const ElementIdentifier element_id) const override {
    // [ECMA-376] 20.4.2.8. Whatever a `wp:anchor` says it is relative to, css
    // flows text around a box only while that box is in the flow.
    return drawing_of(get_node(element_id)).child("wp:anchor")
               ? AnchorType::at_paragraph
               : AnchorType::as_char;
  }
  [[nodiscard]] std::optional<Measure>
  frame_x(const ElementIdentifier element_id) const override {
    const pugi::xml_node position =
        get_frame_inner_node(element_id).child("wp:positionH");
    const std::optional<Measure> offset = read_frame_offset(position);
    if (!offset.has_value() ||
        std::strcmp("column", position.attribute("relativeFrom").value()) !=
            0) {
      return offset;
    }
    const std::int64_t indent = column_indent_(element_id);
    return indent == 0
               ? offset
               : Measure(static_cast<double>(emus(*offset) - indent) / 914400,
                         DynamicUnit("in"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_y(const ElementIdentifier element_id) const override {
    return read_frame_offset(
        get_frame_inner_node(element_id).child("wp:positionV"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_width(const ElementIdentifier element_id) const override {
    const pugi::xml_node inner_node = get_frame_inner_node(element_id);
    return read_emus_attribute(inner_node.child("wp:extent").attribute("cx"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_height(const ElementIdentifier element_id) const override {
    const pugi::xml_node inner_node = get_frame_inner_node(element_id);
    return read_emus_attribute(inner_node.child("wp:extent").attribute("cy"));
  }
  /// An anchored drawing is placed from the column and the paragraph, as
  /// `frame_x` reads it; an inline one sits in the text.
  void frame_move_to(const ElementIdentifier element_id, const Measure &x,
                     const Measure &y) override {
    pugi::xml_node anchor = drawing_of(get_node(element_id)).child("wp:anchor");
    if (!anchor || read_on_off_attribute(anchor.attribute("simplePos"))) {
      throw UnsupportedOperation();
    }
    for (const auto &[name, from, offset] :
         {std::tuple{"wp:positionH", "column",
                     emus(x) + column_indent_(element_id)},
          std::tuple{"wp:positionV", "paragraph", emus(y)}}) {
      pugi::xml_node position = anchor.child(name);
      if (!position) {
        throw UnsupportedOperation();
      }
      xml::set_attribute(position, "relativeFrom", from);
      while (position.first_child()) {
        position.remove_child(position.first_child());
      }
      position.append_child("wp:posOffset")
          .text()
          .set(std::to_string(offset).c_str());
    }
  }
  /// The extent, and the transform of a picture or a shape inside, which
  /// Word sizes the drawing by.
  void frame_resize(const ElementIdentifier element_id, const Measure &width,
                    const Measure &height) override {
    const pugi::xml_node inner = get_frame_inner_node(element_id);
    pugi::xml_node extent = inner.child("wp:extent");
    if (!extent) {
      throw UnsupportedOperation();
    }
    const std::string cx = std::to_string(emus(width));
    const std::string cy = std::to_string(emus(height));
    xml::set_attribute(extent, "cx", cx.c_str());
    xml::set_attribute(extent, "cy", cy.c_str());
    for (const pugi::xpath_node found : inner.select_nodes(
             "a:graphic/a:graphicData/*/*[local-name()='spPr']/a:xfrm/a:ext")) {
      pugi::xml_node inside = found.node();
      xml::set_attribute(inside, "cx", cx.c_str());
      xml::set_attribute(inside, "cy", cy.c_str());
    }
  }
  [[nodiscard]] std::optional<std::int32_t>
  frame_z_index(const ElementIdentifier element_id) const override {
    // [ECMA-376] 20.4.2.3 `behindDoc`, the drawing word paints under the text.
    if (read_on_off_attribute(
            get_frame_inner_node(element_id).attribute("behindDoc"))) {
      return -1;
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<DrawingTransform> frame_transform(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return std::nullopt;
  }
  [[nodiscard]] GraphicStyle
  frame_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node freeform = freeform_of(get_node(element_id));
    GraphicStyle result =
        freeform ? read_rgb_freeform_style(freeform.child("wps:spPr"))
                 : GraphicStyle();
    const GraphicStyle placed =
        read_frame_style(get_frame_inner_node(element_id));
    result.horizontal_position = placed.horizontal_position;
    result.text_wrap = placed.text_wrap;
    return result;
  }
  [[nodiscard]] ShapeType
  frame_shape_type(const ElementIdentifier element_id) const override {
    return frame_path(element_id).has_value() ? ShapeType::custom
                                              : ShapeType::none;
  }
  [[nodiscard]] std::optional<DrawingPath>
  frame_path(const ElementIdentifier element_id) const override {
    return read_freeform_path(
        freeform_of(get_node(element_id)).child("wps:spPr"));
  }

  [[nodiscard]] bool
  image_is_internal(const ElementIdentifier element_id) const override {
    try {
      const AbsPath path = Path(image_href(element_id)).make_absolute();
      return m_document->as_filesystem()->is_file(path);
    } catch (...) { // NOLINT(bugprone-empty-catch): any error => not internal
    }
    return false;
  }
  [[nodiscard]] std::optional<File>
  image_file(const ElementIdentifier element_id) const override {
    const AbsPath path = Path(image_href(element_id)).make_absolute();
    return File(m_document->as_filesystem()->open(path));
  }
  [[nodiscard]] std::string
  image_href(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute ref = node.child("pic:pic")
                                            .child("pic:blipFill")
                                            .child("a:blip")
                                            .attribute("r:embed")) {
      const Relations &relations = m_document->part_relations(node);
      if (const auto rel = relations.find(ref.value());
          rel != std::end(relations)) {
        return resolve_part_path(m_document->part_path(node), rel->second)
            .string();
      }
    }
    // an unresolvable relationship leaves no href rather than a broken one
    return "";
  }
  [[nodiscard]] std::optional<std::string>
  image_description(const ElementIdentifier element_id) const override {
    // `a:graphicData` sits in `a:graphic`, beside the `wp:docPr` of its
    // `wp:inline` or `wp:anchor`
    return read_image_description(
        get_node(element_id).parent().parent().child("wp:docPr"));
  }

private:
  Document *m_document{nullptr};

  void renumber_lists_() const {
    resolve_list_numbering(*m_registry, m_document->numbering_registry(),
                           m_document->root_element());
  }

  /// What @ref take_section_ keeps a replaced `w:sectPr` as, in the removed
  /// paragraph.
  static constexpr const char *replaced_section_ = "odr:sectPr";

  /// Gives @p paragraph the section that ends with @p next, merged into it. One
  /// it ended itself goes: the sections are one now.
  static void take_section_(pugi::xml_node paragraph,
                            const pugi::xml_node next) {
    pugi::xml_node next_properties = next.child("w:pPr");
    const pugi::xml_node section = next_properties.child("w:sectPr");
    if (!section) {
      return;
    }
    pugi::xml_node properties = paragraph.child("w:pPr");
    if (!properties) {
      properties = paragraph.prepend_child("w:pPr");
    }
    if (const pugi::xml_node own = properties.child("w:sectPr")) {
      properties.insert_copy_before(section, own);
      next_properties.append_move(own).set_name(replaced_section_);
      return;
    }
    // [ECMA-376] 17.3.1.26: only `w:pPrChange` follows it
    if (const pugi::xml_node change = properties.child("w:pPrChange")) {
      properties.insert_copy_before(section, change);
    } else {
      properties.append_copy(section);
    }
  }

  /// Undoes @ref take_section_.
  static void return_section_(const pugi::xml_node paragraph,
                              const pugi::xml_node next) {
    pugi::xml_node next_properties = next.child("w:pPr");
    if (!next_properties.child("w:sectPr")) {
      return;
    }
    pugi::xml_node properties = paragraph.child("w:pPr");
    const pugi::xml_node taken = properties.child("w:sectPr");
    if (const pugi::xml_node own = next_properties.child(replaced_section_)) {
      properties.insert_move_before(own, taken).set_name("w:sectPr");
    }
    properties.remove_child(taken);
  }

  [[nodiscard]] static bool is_list_paragraph(const pugi::xml_node node) {
    return std::string_view(node.name()) == "w:p" &&
           node.child("w:pPr").child("w:numPr");
  }

  /// The block before @p node, past what the registry does not know.
  [[nodiscard]] static pugi::xml_node
  paragraph_before_(const pugi::xml_node node) {
    pugi::xml_node before = node.previous_sibling();
    while (before && std::string_view(before.name()) != "w:p" &&
           std::string_view(before.name()) != "w:tbl") {
      before = before.previous_sibling();
    }
    return before;
  }

  [[nodiscard]] static pugi::xml_node
  paragraph_after_(const pugi::xml_node node) {
    pugi::xml_node after = node.next_sibling();
    while (after && std::string_view(after.name()) != "w:p" &&
           std::string_view(after.name()) != "w:tbl") {
      after = after.next_sibling();
    }
    return after;
  }

  /// The `w:numId` of the nearest paragraph before @p node that numbers the
  /// first level, one that shares its numbering if there is any, empty where
  /// there is none.
  [[nodiscard]] std::string numbered_before_(const pugi::xml_node node) const {
    const std::string own = list_num_id(node);
    std::string nearest;
    std::string shared;
    for (const pugi::xpath_node each :
         node.root().select_nodes("//w:p[w:pPr/w:numPr]")) {
      if (each.node() == node) {
        break;
      }
      if (const std::string num_id = list_num_id(each.node());
          list_level(each.node()) == 0 &&
          kind_of_(num_id, 0) == ListType::ordered) {
        nearest = num_id;
        if (m_document->numbering_registry().shares_numbering(num_id, own)) {
          shared = num_id;
        }
      }
    }
    return shared.empty() ? nearest : shared;
  }

  [[nodiscard]] ListType kind_of_(const std::string &num_id,
                                  const std::uint32_t level) const {
    const ListNumberFormat format =
        m_document->numbering_registry().level(num_id, level).format();
    return format == ListNumberFormat::bullet ||
                   format == ListNumberFormat::none
               ? ListType::unordered
               : ListType::ordered;
  }

  /// Whether items of @p num_id show a marker on @p level.
  [[nodiscard]] bool shows_marker_(const std::string &num_id,
                                   const std::uint32_t level) const {
    const ListLevel definition =
        m_document->numbering_registry().level(num_id, level);
    return definition.format() != ListNumberFormat::none &&
           !definition.label().empty();
  }

  /// Whether the items around the list item @p node that share its numbering
  /// are all headings, as it is.
  [[nodiscard]] bool numbers_headings_(const pugi::xml_node node) const {
    const std::string num_id = list_num_id(node);
    const auto in_list = [&](const pugi::xml_node each) {
      return is_list_paragraph(each) &&
             m_document->numbering_registry().shares_numbering(
                 list_num_id(each), num_id);
    };
    const StyleRegistry &styles = m_document->style_registry();
    for (pugi::xml_node at = node; in_list(at); at = paragraph_before_(at)) {
      if (!styles.is_heading(at)) {
        return false;
      }
    }
    for (pugi::xml_node at = node; in_list(at); at = paragraph_after_(at)) {
      if (!styles.is_heading(at)) {
        return false;
      }
    }
    return true;
  }

  /// The `w:numId` of the paragraph or a neighbour that shares its numbering
  /// with @p list's, else @p list's; without a style, its own of that kind,
  /// else a neighbour's that shows a marker and does not number headings, else
  /// the document's default.
  [[nodiscard]] std::string num_id_for_(const ElementIdentifier element_id,
                                        const ParagraphList &list) const {
    const NumberingRegistry &numbering = m_document->numbering_registry();
    if (list.has_style() && !numbering.has(list.style())) {
      throw std::invalid_argument("no numbering " + list.style());
    }
    const pugi::xml_node node = get_node(element_id);
    for (const pugi::xml_node near :
         {node, paragraph_before_(node), paragraph_after_(node)}) {
      if (is_list_paragraph(near) &&
          (list.has_style()
               ? numbering.shares_numbering(list_num_id(near), list.style())
               : kind_of_(list_num_id(near), list.level()) == list.type() &&
                     (near == node ||
                      (shows_marker_(list_num_id(near), list.level()) &&
                       !numbers_headings_(near))))) {
        return list_num_id(near);
      }
    }
    if (list.has_style()) {
      return list.style();
    }
    return m_document->default_numbering(
        list.type(),
        list.has_indent() ? std::optional(list.indent()) : std::nullopt);
  }

  /// Builds the lists around @p paragraph_id again from the `w:numPr` of
  /// their paragraphs, as the parser does.
  void relist_(const ElementIdentifier paragraph_id) const {
    const auto is_list = [&](const ElementIdentifier id) {
      return id != null_element_id && element_type(id) == ElementType::list;
    };
    ElementIdentifier top_id = paragraph_id;
    for (ElementIdentifier up_id = element_parent(paragraph_id);
         is_list(up_id) || element_type(up_id) == ElementType::list_item;
         up_id = element_parent(up_id)) {
      if (is_list(up_id)) {
        top_id = up_id;
      }
    }
    const ElementIdentifier parent_id = element_parent(top_id);
    std::vector<ElementIdentifier> region{top_id};
    if (const ElementIdentifier previous_id = element_previous_sibling(top_id);
        is_list(previous_id)) {
      region.insert(region.begin(), previous_id);
    }
    if (const ElementIdentifier next_id = element_next_sibling(top_id);
        is_list(next_id)) {
      region.push_back(next_id);
    }
    const ElementIdentifier anchor_id =
        element_previous_sibling(region.front());

    // in document order: a paragraph, or the first child of a list or item
    // and then what follows it there
    std::vector<ElementIdentifier> paragraphs;
    std::vector<ElementIdentifier> pending(region.rbegin(), region.rend());
    while (!pending.empty()) {
      const ElementIdentifier id = pending.back();
      pending.pop_back();
      if (element_type(id) == ElementType::paragraph) {
        paragraphs.push_back(id);
        continue;
      }
      std::vector<ElementIdentifier> children;
      for (ElementIdentifier child_id = element_first_child(id);
           child_id != null_element_id;
           child_id = element_next_sibling(child_id)) {
        children.push_back(child_id);
      }
      pending.insert(pending.end(), children.rbegin(), children.rend());
    }
    for (const ElementIdentifier id : region) {
      m_registry->unlink_child(id);
    }
    for (const ElementIdentifier id : paragraphs) {
      if (element_parent(id) != null_element_id) {
        m_registry->unlink_child(id);
      }
    }

    ElementIdentifier after_id = anchor_id;
    const auto place = [&](const ElementIdentifier id) {
      if (after_id != null_element_id) {
        m_registry->insert_sibling_after(after_id, id);
      } else if (const ElementIdentifier first_id =
                     element_first_child(parent_id);
                 first_id != null_element_id) {
        m_registry->insert_sibling_before(first_id, id);
      } else {
        m_registry->append_child(parent_id, id);
      }
      after_id = id;
    };
    for (auto it = paragraphs.begin(); it != paragraphs.end();) {
      if (!is_list_paragraph(get_node(*it))) {
        place(*it++);
        continue;
      }
      const pugi::xml_node first = get_node(*it);
      const auto end = std::find_if(
          std::next(it), paragraphs.end(), [&](const ElementIdentifier id) {
            return !is_list_paragraph(get_node(id)) ||
                   !continues_list(m_document->numbering_registry(), first,
                                   get_node(id));
          });
      place(link_list(*m_registry, std::span(it, end)));
      it = end;
    }
  }

  [[nodiscard]] pugi::xml_node
  get_node(const ElementIdentifier element_id) const {
    return m_registry->element_at(element_id).node;
  }

  /// Whether @p element_id is a run of nothing but anchored drawings, or empty
  /// as one leaves it.
  [[nodiscard]] bool
  holds_only_drawings_(const ElementIdentifier element_id) const {
    if (element_type(element_id) != ElementType::span) {
      return false;
    }
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = element_next_sibling(id)) {
      if (element_type(id) != ElementType::frame ||
          frame_anchor_type(id) != AnchorType::at_paragraph) {
        return false;
      }
    }
    return true;
  }

  /// How far, in EMUs, the paragraph of the frame @p element_id is indented:
  /// `relativeFrom="column"` counts from the column, the renderer from the
  /// paragraph.
  [[nodiscard]] std::int64_t
  column_indent_(ElementIdentifier element_id) const {
    while (element_id != null_element_id &&
           element_type(element_id) != ElementType::paragraph) {
      element_id = element_parent(element_id);
    }
    if (element_id == null_element_id) {
      return 0;
    }
    const pugi::xml_node node = get_node(element_id);
    if (is_list_paragraph(node) && !node.child("w:pPr").child("w:ind")) {
      return list_indent_(node);
    }
    const std::optional<Measure> indent =
        paragraph_style(element_id).margin.left;
    return indent.has_value() ? emus(*indent) : 0;
  }

  /// Moves the drawings under @p element_id that are placed from the column by
  /// @p offset, in EMUs, to keep them where they are in an indented paragraph.
  void move_drawings_(const ElementIdentifier element_id,
                      const std::int64_t offset) const {
    if (offset == 0) {
      return;
    }
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = element_next_sibling(id)) {
      if (element_type(id) != ElementType::frame) {
        move_drawings_(id, offset);
        continue;
      }
      const pugi::xml_node position =
          get_frame_inner_node(id).child("wp:positionH");
      if (pugi::xml_node x = position.child("wp:posOffset");
          x && std::strcmp(position.attribute("relativeFrom").value(),
                           "column") == 0) {
        x.text().set(x.text().as_llong() + offset);
      }
    }
  }

  /// Where, in EMUs, the label of the list item @p paragraph starts.
  [[nodiscard]] std::int64_t
  list_indent_(const pugi::xml_node paragraph) const {
    const pugi::xml_node level =
        m_document->numbering_registry()
            .abstract_numbering(list_num_id(paragraph))
            .find_child_by_attribute(
                "w:lvl", "w:ilvl",
                std::to_string(list_level(paragraph)).c_str());
    const pugi::xml_node indent = level.child("w:pPr").child("w:ind");
    const auto length = [&](const char *name) {
      const std::optional<Measure> value =
          read_twips_attribute(indent.attribute(name));
      return value.has_value() ? emus(*value) : 0;
    };
    return length(indent.attribute("w:start") ? "w:start" : "w:left") -
           length("w:hanging");
  }

  /// A `wp:docPr` id no drawing of the document has.
  [[nodiscard]] std::uint64_t next_drawing_id_() const {
    std::uint64_t last_id = 0;
    for (const pugi::xpath_node &properties :
         get_node(m_document->root_element()).select_nodes(".//wp:docPr")) {
      last_id =
          std::max(last_id, static_cast<std::uint64_t>(
                                properties.node().attribute("id").as_ullong()));
    }
    return last_id + 1;
  }

  /// A `relativeHeight` above every drawing of the main part; Word stacks
  /// those of headers and footers apart.
  [[nodiscard]] std::uint32_t next_drawing_height_() const {
    // where Word starts counting
    constexpr std::uint32_t lowest = 251658240;
    const pugi::xml_node root = get_node(m_document->root_element()).root();
    std::uint64_t next = lowest;
    std::vector<pugi::xml_attribute> heights;
    for (const pugi::xpath_node &anchor :
         root.select_nodes("//wp:anchor/@relativeHeight")) {
      heights.push_back(anchor.attribute());
      next = std::max<std::uint64_t>(next, heights.back().as_ullong() + 1);
    }
    // the `z-index` of a vml shape is on the same scale
    for (const pugi::xpath_node &shape : root.select_nodes("//v:*/@style")) {
      next = std::max(next, vml_z_index(shape.attribute().value()) + 1);
    }
    if (next > std::numeric_limits<std::uint32_t>::max()) {
      std::ranges::stable_sort(heights, {}, [](const pugi::xml_attribute at) {
        return at.as_ullong();
      });
      next = lowest;
      for (pugi::xml_attribute height : heights) {
        height.set_value(next++);
      }
    }
    return static_cast<std::uint32_t>(next);
  }

  /// Fills @p drawing as an inline picture of @p image ([ECMA-376]
  /// 20.4.2.8, 20.2.2.5), and parses it.
  [[nodiscard]] ElementIdentifier
  write_drawing_(pugi::xml_node drawing, const abstract::NewImage &image) {
    const std::string id = std::to_string(next_drawing_id_());
    const std::string name = "Picture " + id;
    const std::string cx = std::to_string(emus(image.width));
    const std::string cy = std::to_string(emus(image.height));
    const std::string relationship = m_document->add_media(image);

    pugi::xml_node inline_ = drawing.append_child("wp:inline");
    inline_.append_attribute("xmlns:wp")
        .set_value("http://schemas.openxmlformats.org/drawingml/2006/"
                   "wordprocessingDrawing");
    pugi::xml_node extent = inline_.append_child("wp:extent");
    extent.append_attribute("cx").set_value(cx.c_str());
    extent.append_attribute("cy").set_value(cy.c_str());
    pugi::xml_node properties = inline_.append_child("wp:docPr");
    properties.append_attribute("id").set_value(id.c_str());
    properties.append_attribute("name").set_value(name.c_str());
    pugi::xml_node graphic = inline_.append_child("a:graphic");
    graphic.append_attribute("xmlns:a").set_value(
        "http://schemas.openxmlformats.org/drawingml/2006/main");
    pugi::xml_node data = graphic.append_child("a:graphicData");
    data.append_attribute("uri").set_value(
        "http://schemas.openxmlformats.org/drawingml/2006/picture");
    pugi::xml_node picture = data.append_child("pic:pic");
    picture.append_attribute("xmlns:pic")
        .set_value("http://schemas.openxmlformats.org/drawingml/2006/picture");
    pugi::xml_node names = picture.append_child("pic:nvPicPr");
    pugi::xml_node own = names.append_child("pic:cNvPr");
    own.append_attribute("id").set_value("0");
    own.append_attribute("name").set_value(name.c_str());
    names.append_child("pic:cNvPicPr");
    pugi::xml_node fill = picture.append_child("pic:blipFill");
    pugi::xml_node blip = fill.append_child("a:blip");
    blip.append_attribute("xmlns:r").set_value(
        "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
    blip.append_attribute("r:embed").set_value(relationship.c_str());
    fill.append_child("a:stretch").append_child("a:fillRect");
    pugi::xml_node shape = picture.append_child("pic:spPr");
    pugi::xml_node xfrm = shape.append_child("a:xfrm");
    pugi::xml_node offset = xfrm.append_child("a:off");
    offset.append_attribute("x").set_value("0");
    offset.append_attribute("y").set_value("0");
    pugi::xml_node size = xfrm.append_child("a:ext");
    size.append_attribute("cx").set_value(cx.c_str());
    size.append_attribute("cy").set_value(cy.c_str());
    pugi::xml_node geometry = shape.append_child("a:prstGeom");
    geometry.append_attribute("prst").set_value("rect");
    geometry.append_child("a:avLst");

    return parse_tree(*m_registry, m_document->numbering_registry(), drawing);
  }

  /// @p element_id where it is a `w:r`, else a new last `w:r` in it.
  /// [ECMA-376] 17.3.3.31: it inherits the paragraph-mark properties except
  /// revision marks (17.3.1.29).
  [[nodiscard]] ElementIdentifier
  append_run_(const ElementIdentifier element_id) {
    const ElementType type = element_type(element_id);
    if (type == ElementType::span) {
      return element_id;
    }
    if (type != ElementType::paragraph && type != ElementType::link) {
      throw UnsupportedOperation();
    }
    pugi::xml_node parent = get_node(element_id);
    pugi::xml_node run = parent.append_child("w:r");
    if (const pugi::xml_node mark = parent.child("w:pPr").child("w:rPr");
        mark && type == ElementType::paragraph) {
      static constexpr std::array<std::string_view, 5> revisions = {
          "w:ins", "w:del", "w:moveFrom", "w:moveTo", "w:rPrChange"};
      pugi::xml_node properties = run.append_child("w:rPr");
      for (const pugi::xml_node child : mark.children()) {
        if (!std::ranges::contains(revisions, std::string_view(child.name()))) {
          properties.append_copy(child);
        }
      }
    }
    const auto &[run_id, unused] =
        m_registry->create_element(ElementType::span, run);
    m_registry->append_child(element_id, run_id);
    return run_id;
  }

  [[nodiscard]] pugi::xml_node
  get_frame_inner_node(const ElementIdentifier element_id) const {
    const pugi::xml_node node = drawing_of(get_node(element_id));
    if (const pugi::xml_node anchor = node.child("wp:anchor")) {
      return anchor;
    }
    if (const pugi::xml_node inline_node = node.child("wp:inline")) {
      return inline_node;
    }
    return {};
  }

  /// The table's rows, each filling the grid with its cells alone.
  /// @throws UnsupportedOperation for a row that skips grid columns, holds a
  /// cell in a content control or fills a grid of another width.
  [[nodiscard]] std::vector<pugi::xml_node>
  table_rows_(const ElementIdentifier element_id) const {
    const pugi::xml_node table = get_node(element_id);
    std::uint32_t columns = 0;
    for ([[maybe_unused]] const pugi::xml_node column :
         table.child("w:tblGrid").children("w:gridCol")) {
      ++columns;
    }
    std::vector<pugi::xml_node> rows;
    for (const pugi::xml_node child : table.children()) {
      const std::string_view name = child.name();
      if (name == "w:tblPr" || name == "w:tblGrid") {
        continue;
      }
      if (name != "w:tr" || child.child("w:trPr").child("w:gridBefore") ||
          child.child("w:trPr").child("w:gridAfter") || child.child("w:sdt") ||
          child.child("w:customXml")) {
        throw UnsupportedOperation();
      }
      std::uint32_t filled = 0;
      for (const pugi::xml_node cell : child.children("w:tc")) {
        filled += grid_span_(cell);
      }
      if (filled != columns) {
        throw UnsupportedOperation();
      }
      rows.push_back(child);
    }
    return rows;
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

  [[nodiscard]] static std::uint32_t grid_span_(const pugi::xml_node cell) {
    return cell.child("w:tcPr")
        .child("w:gridSpan")
        .attribute("w:val")
        .as_uint(1);
  }
  static void set_grid_span_(pugi::xml_node cell, const std::uint32_t span) {
    pugi::xml_node properties = cell.child("w:tcPr");
    if (span <= 1) {
      properties.remove_child("w:gridSpan");
      return;
    }
    pugi::xml_node grid_span = properties.child("w:gridSpan");
    if (!grid_span) {
      // [ECMA-376] 17.4.66: `w:gridSpan` follows `w:cnfStyle` and `w:tcW`
      pugi::xml_node before = properties.child("w:tcW");
      if (!before) {
        before = properties.child("w:cnfStyle");
      }
      grid_span = before ? properties.insert_child_after("w:gridSpan", before)
                         : properties.prepend_child("w:gridSpan");
    }
    xml::set_attribute(grid_span, "w:val", std::to_string(span).c_str());
  }

  /// Fills @p cell as an empty one with the properties of @p like, less its
  /// merge down unless @p continues; @p width, where given, replaces its
  /// width and its span.
  static void write_cell_(pugi::xml_node cell, const pugi::xml_node like,
                          const bool continues, const std::string &width) {
    if (const pugi::xml_node properties = like.child("w:tcPr")) {
      pugi::xml_node copy = cell.append_copy(properties);
      if (!continues) {
        copy.remove_child("w:vMerge");
      }
      if (!width.empty()) {
        copy.remove_child("w:gridSpan");
        pugi::xml_node cell_width = copy.child("w:tcW");
        if (!cell_width) {
          cell_width = copy.prepend_child("w:tcW");
        }
        xml::set_attribute(cell_width, "w:w", width.c_str());
        xml::set_attribute(cell_width, "w:type", "dxa");
      }
    }
    pugi::xml_node paragraph = cell.append_child("w:p");
    if (const pugi::xml_node properties = like.child("w:p").child("w:pPr")) {
      paragraph.append_copy(properties);
    }
  }

  /// Relinks the columns after an edit, preserving the surviving ids.
  void relink_columns_(const ElementIdentifier element_id,
                       const std::uint32_t at, const std::uint32_t count,
                       const bool insert) {
    std::vector<pugi::xml_node> columns;
    for (const pugi::xml_node node :
         get_node(element_id).child("w:tblGrid").children("w:gridCol")) {
      columns.push_back(node);
    }
    xml::TreeEditor(*m_registry)
        .relink_columns(element_id, columns, at, count, insert);
  }

  /// A `w:vMerge` continues the merge above unless it says `w:val="restart"`.
  [[nodiscard]] static bool is_merge_continuation(const pugi::xml_node merge) {
    if (!merge) {
      return false;
    }
    const pugi::xml_attribute val = merge.attribute("w:val");
    return !val || std::strcmp(val.value(), "continue") == 0;
  }

  /// The cell the previous row puts at this one's grid column, if any.
  [[nodiscard]] static pugi::xml_node
  get_cell_above(const pugi::xml_node cell_node) {
    return get_cell_at_grid_column(cell_node.parent().previous_sibling("w:tr"),
                                   get_grid_column(cell_node));
  }

  /// Grid column a `w:tc` starts at, i.e. the preceding cells' `w:gridSpan`s.
  [[nodiscard]] static std::uint32_t
  get_grid_column(const pugi::xml_node cell_node) {
    std::uint32_t grid_column = 0;
    for (pugi::xml_node sibling = cell_node.previous_sibling("w:tc"); sibling;
         sibling = sibling.previous_sibling("w:tc")) {
      grid_column += sibling.child("w:tcPr")
                         .child("w:gridSpan")
                         .attribute("w:val")
                         .as_uint(1);
    }
    return grid_column;
  }

  [[nodiscard]] static pugi::xml_node
  get_cell_at_grid_column(const pugi::xml_node row_node,
                          const std::uint32_t grid_column) {
    std::uint32_t column = 0;
    for (const pugi::xml_node cell_node : row_node.children("w:tc")) {
      if (column == grid_column) {
        return cell_node;
      }
      if (column > grid_column) {
        break;
      }
      column += cell_node.child("w:tcPr")
                    .child("w:gridSpan")
                    .attribute("w:val")
                    .as_uint(1);
    }
    return {};
  }

  [[nodiscard]] static std::string get_text(const pugi::xml_node node) {
    const std::string name = node.name();

    if (name == "w:t") {
      return node.text().get();
    }
    if (name == "w:tab") {
      return "\t";
    }

    return "";
  }

  [[nodiscard]] ResolvedStyle
  get_partial_style(const ElementIdentifier element_id) const {
    const ElementRegistry::Element &element =
        m_registry->element_at(element_id);
    if (element.type == ElementType::paragraph) {
      return m_document->style_registry().partial_paragraph_style(element.node);
    }
    if (element.type == ElementType::span) {
      return m_document->style_registry().partial_text_style(element.node);
    }
    if (element.type == ElementType::table) {
      return m_document->style_registry().partial_table_style(element.node);
    }
    return {};
  }

  [[nodiscard]] ResolvedStyle
  get_intermediate_style(const ElementIdentifier element_id) const {
    const ElementIdentifier parent_id = element_parent(element_id);
    ResolvedStyle base;
    if (parent_id == null_element_id) {
      base = m_document->style_registry().default_style()->resolved();
    } else {
      base = get_intermediate_style(parent_id);
    }
    base.override(get_partial_style(element_id));
    return base;
  }
};

EngineAdapters create_adapters(Document &document, ElementRegistry &registry) {
  auto adapter = std::make_unique<ElementAdapter>(document, registry);
  ElementAdapter *raw = adapter.get();
  return {.element = std::move(adapter), .element_editor = raw};
}

} // namespace

} // namespace odr::internal::ooxml::text
