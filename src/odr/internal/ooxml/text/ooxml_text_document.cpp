#include <odr/internal/ooxml/text/ooxml_text_document.hpp>

#include <odr/exceptions.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/text/ooxml_text_parser.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace odr::internal::ooxml::text {

namespace {
EngineAdapters create_adapters(const Document &document,
                               ElementRegistry &registry);

/// `w:top` and `w:bottom` are signed: a negative margin lets the header flow
/// into the body, which as a CSS margin would push the text off the page.
std::optional<Measure> read_page_margin(const pugi::xml_attribute attribute) {
  const std::optional<Measure> margin = read_twips_attribute(attribute);
  if (margin.has_value() && margin->magnitude() < 0) {
    return Measure(0, margin->unit());
  }
  return margin;
}

/// [ECMA-376] 17.6.17 `w:sectPr`. The body's own are the *last* section's, so
/// the first in document order is the one the document opens with.
PageLayout read_page_layout(const pugi::xml_node body) {
  const pugi::xml_node section_properties =
      body.select_node(".//w:sectPr").node();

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
} // namespace

Document::Document(std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : internal::Document(FileType::office_open_xml_document, DocumentType::text,
                         std::move(files), encryption_state,
                         std::move(archive)) {
  m_document_xml = xml::parse(*m_files, AbsPath("/word/document.xml"));
  if (m_files->is_file(AbsPath("/word/styles.xml"))) {
    m_styles_xml = xml::parse(*m_files, AbsPath("/word/styles.xml"));
  }

  // Optional: a document without a single list carries no numbering part.
  if (m_files->exists(AbsPath("/word/numbering.xml"))) {
    m_numbering_xml = xml::parse(*m_files, AbsPath("/word/numbering.xml"));
  }

  m_document_relations =
      parse_relationships(*m_files, AbsPath("/word/document.xml"));

  m_page_layout =
      read_page_layout(m_document_xml.document_element().child("w:body"));

  m_root_element = parse_tree(
      m_element_registry, m_document_xml.document_element().child("w:body"));

  pugi::xml_document theme;
  if (const auto path = parse_relationship_target(
          *m_files, AbsPath("/word/document.xml"), "theme");
      path.has_value() && m_files->is_file(*path)) {
    theme = xml::parse(*m_files, *path);
  }
  m_style_registry =
      StyleRegistry(m_styles_xml.document_element(), theme.document_element());
  m_numbering_registry = NumberingRegistry(m_numbering_xml.document_element(),
                                           m_styles_xml.document_element());

  resolve_list_numbering(m_element_registry, m_numbering_registry,
                         m_root_element);

  set_adapters_(create_adapters(*this, m_element_registry));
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

const Relations &Document::document_relations() const {
  return m_document_relations;
}

const PageLayout &Document::page_layout() const { return m_page_layout; }

bool Document::is_editable() const noexcept { return true; }

bool Document::is_savable(const bool encrypted) const noexcept {
  return !encrypted && !is_decrypted();
}

void Document::save(std::ostream &out) const {
  if (!is_savable(false)) {
    throw UnsupportedOperation();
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
    if (abs_path == AbsPath("/word/document.xml")) {
      std::stringstream content;
      xml::print_document(m_document_xml, content);
      auto tmp = std::make_shared<MemoryFile>(content.str());
      archive.insert_file(std::end(archive), rel_path, tmp);
      continue;
    }
    archive.insert_file(std::end(archive), rel_path, m_files->open(abs_path));
  }

  archive.save(out);
}

void Document::save(std::ostream & /*out*/, const char * /*password*/) const {
  throw UnsupportedOperation();
}

namespace {

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::TextRootAdapter, abstract::LineBreakAdapter,
    abstract::ParagraphAdapter, abstract::SpanAdapter, abstract::TextAdapter,
    abstract::LinkAdapter, abstract::BookmarkAdapter, abstract::ListAdapter,
    abstract::ListItemAdapter, abstract::TableAdapter,
    abstract::TableColumnAdapter, abstract::TableRowAdapter,
    abstract::TableCellAdapter, abstract::FrameAdapter, abstract::ImageAdapter>;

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
  ElementAdapter(const Document &document, ElementRegistry &registry)
      : AdapterBase(registry), m_document(&document) {}

  [[nodiscard]] bool element_is_editable(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return true;
  }

  [[nodiscard]] PageLayout text_root_page_layout(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return m_document->page_layout();
  }
  [[nodiscard]] ElementIdentifier text_root_first_master_page(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }

  [[nodiscard]] TextStyle
  line_break_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ElementIdentifier
  paragraph_split(const ElementIdentifier element_id,
                  const ElementIdentifier after_id) const override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.split(element_id, after_id);
    // each `w:p` with a `w:numPr` is an item, and the copy kept it
    if (const ElementIdentifier item_id = element_parent(element_id);
        element_type(item_id) == ElementType::list_item) {
      static_cast<void>(editor.split(item_id, element_id));
      renumber_lists_();
    }
    return next_id;
  }

  void paragraph_merge_next(const ElementIdentifier element_id) const override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.next_across_lists(element_id);
    if (next_id == null_element_id ||
        element_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("no paragraph follows the one to merge into");
    }
    editor.merge(element_id, next_id);
    renumber_lists_();
  }

  void paragraph_unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) const override {
    TreeEditor(*m_registry).unmerge(element_id, after_id, next_id);
    renumber_lists_();
  }

  [[nodiscard]] ElementIdentifier
  paragraph_insert_after(const ElementIdentifier element_id) const override {
    return TreeEditor(*m_registry).insert_sibling_after(element_id);
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).paragraph_style;
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  void paragraph_set_style(const ElementIdentifier element_id,
                           const ParagraphStyle &style) const override {
    if (!style.text_align.has_value()) {
      throw std::invalid_argument("paragraph alignment is missing");
    }
    pugi::xml_node node = get_node(element_id);
    pugi::xml_node properties = node.child("w:pPr");
    if (!properties) {
      properties = node.prepend_child("w:pPr");
    }
    pugi::xml_node jc = properties.child("w:jc");
    if (!jc) {
      jc =
          xml::insert_in_sequence(properties, "w:jc", paragraph_property_order);
    }
    xml::set_attribute(jc, "w:val", jc_value(*style.text_align));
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
                        const std::string &text) const override {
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
              const std::string &text) const override {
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
                         const Placement where) const override {
    return TreeEditor(*m_registry)
        .insert_beside(element_id, where, "w:br", ElementType::line_break);
  }

  [[nodiscard]] ElementIdentifier
  element_append_line_break(const ElementIdentifier element_id) const override {
    const ElementIdentifier run_id = append_run_(element_id);
    const auto &[new_id, unused] = m_registry->create_element(
        ElementType::line_break, get_node(run_id).append_child("w:br"));
    m_registry->append_child(run_id, new_id);
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_text(const ElementIdentifier element_id,
                      const std::string &text) const override {
    const ElementIdentifier run_id = append_run_(element_id);
    const NodeSpan span = write_text_nodes(get_node(run_id), {}, text, "w");
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    m_registry->append_child(run_id, new_id);
    return new_id;
  }

  void element_remove(const ElementIdentifier element_id) const override {
    TreeEditor(*m_registry).remove(element_id);
  }

  ElementIdentifier
  element_restore(const ElementIdentifier element_id) const override {
    return TreeEditor(*m_registry).restore(element_id);
  }

  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  /// Cuts the `w:r` around the run, each part keeping the `w:rPr`, and
  /// writes into the part that holds the run.
  void text_set_style(const ElementIdentifier element_id,
                      const TextStyle &style) const override {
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
  }

  [[nodiscard]] std::string
  link_href(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_attribute anchor = node.attribute("w:anchor"); anchor) {
      return std::string("#") + anchor.value();
    }
    if (const pugi::xml_attribute ref = node.attribute("r:id"); ref) {
      const Relations &relations = m_document->document_relations();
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

  [[nodiscard]] TextStyle
  list_item_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ListType
  list_type(const ElementIdentifier element_id) const override {
    return m_registry->list_type(element_id);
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
    return get_node(element_id).child("wp:anchor") ? AnchorType::at_paragraph
                                                   : AnchorType::as_char;
  }
  [[nodiscard]] std::optional<Measure>
  frame_x(const ElementIdentifier element_id) const override {
    return read_frame_offset(
        get_frame_inner_node(element_id).child("wp:positionH"));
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
    return read_frame_style(get_frame_inner_node(element_id));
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
      const Relations &relations = m_document->document_relations();
      if (const auto rel = relations.find(ref.value());
          rel != std::end(relations)) {
        return resolve_part_path(AbsPath("/word/document.xml"), rel->second)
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
  const Document *m_document{nullptr};

  void renumber_lists_() const {
    resolve_list_numbering(*m_registry, m_document->numbering_registry(),
                           m_document->root_element());
  }

  [[nodiscard]] pugi::xml_node
  get_node(const ElementIdentifier element_id) const {
    return m_registry->element_at(element_id).node;
  }

  /// @p element_id where it is a `w:r`, else a new last `w:r` in it.
  /// [ECMA-376] 17.3.3.31: it inherits the paragraph-mark properties except
  /// revision marks (17.3.1.29).
  [[nodiscard]] ElementIdentifier
  append_run_(const ElementIdentifier element_id) const {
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
        if (std::ranges::find(revisions, std::string_view(child.name())) ==
            std::end(revisions)) {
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
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_node anchor = node.child("wp:anchor")) {
      return anchor;
    }
    if (const pugi::xml_node inline_node = node.child("wp:inline")) {
      return inline_node;
    }
    return {};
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

EngineAdapters create_adapters(const Document &document,
                               ElementRegistry &registry) {
  return {.element = std::make_unique<ElementAdapter>(document, registry)};
}

} // namespace

} // namespace odr::internal::ooxml::text
