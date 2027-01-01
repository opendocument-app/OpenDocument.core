#include <odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_document.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/table_position.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/pen_stroke.hpp>
#include <odr/internal/common/sheet_edits.hpp>
#include <odr/internal/common/table_range.hpp>
#include <odr/internal/formula/formula_ast.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/formula/formula_value.hpp>
#include <odr/internal/formula/formula_writer.hpp>
#include <odr/internal/ooxml/ooxml_crypto.hpp>
#include <odr/internal/ooxml/ooxml_geometry.hpp>
#include <odr/internal/ooxml/ooxml_namespace.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_parser.hpp>
#include <odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_references.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/xml/xml_tree_edit.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <ostream>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace odr::internal::ooxml::spreadsheet {

namespace {

/// ECMA-376 18.3.1.40: the range an array formula states it fills, nothing
/// for a formula that is no array.
std::optional<TableDimensions> array_span_of(const pugi::xml_node formula) {
  if (std::string_view(formula.attribute("t").value()) != "array") {
    return std::nullopt;
  }
  const std::string ref = formula.attribute("ref").value();
  if (!ref.contains(':')) {
    return TableDimensions(1, 1);
  }
  const TableRange range(ref);
  const auto [top, bottom] = std::minmax(range.from().row, range.to().row);
  const auto [left, right] =
      std::minmax(range.from().column, range.to().column);
  return TableDimensions(bottom - top + 1, right - left + 1);
}

EngineAdapters create_adapters(Document &document, ElementRegistry &registry);

/// The `workbook` `calcPr`, appended where it is missing. ECMA-376 18.2.27
/// orders the children, so a new one goes before the first that must follow it.
pugi::xml_node calc_pr(pugi::xml_node workbook) {
  if (const pugi::xml_node existing = workbook.child("calcPr")) {
    return existing;
  }
  static constexpr std::array<std::string_view, 9> after = {
      "oleSize",        "customWorkbookViews", "pivotCaches",
      "smartTagPr",     "smartTagTypes",       "webPublishing",
      "fileRecoveryPr", "webPublishObjects",   "extLst"};
  for (const pugi::xml_node child : workbook.children()) {
    if (std::ranges::contains(after, std::string_view(child.name()))) {
      return workbook.insert_child_before("calcPr", child);
    }
  }
  return workbook.append_child("calcPr");
}

/// Declares @p name as @p uri on @p node, where nothing above it does.
void declare_namespace(pugi::xml_node node, const char *name, const char *uri) {
  for (pugi::xml_node at = node; at; at = at.parent()) {
    if (at.attribute(name)) {
      return;
    }
  }
  node.append_attribute(name).set_value(uri);
}

void declare_drawing_namespaces(const pugi::xml_node node) {
  declare_namespace(
      node, "xmlns:xdr",
      "http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing");
  declare_namespace(node, "xmlns:a",
                    "http://schemas.openxmlformats.org/drawingml/2006/main");
}
} // namespace

Document::Document(std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : internal::Document(FileType::office_open_xml_workbook,
                         DocumentType::spreadsheet, std::move(files),
                         encryption_state, std::move(archive)) {
  const AbsPath workbook_path("/xl/workbook.xml");
  const auto [workbook_xml, workbook_relations] = parse_xml_(workbook_path);
  m_written_parts.push_back(workbook_path);
  if (workbook_xml.document_element()
          .child("workbookPr")
          .attribute("date1904")
          .as_bool()) {
    m_epoch = number_format::Epoch::from_1904;
  }
  const std::optional<AbsPath> styles_target =
      parse_relationship_target(*m_files, workbook_path, "styles");
  const AbsPath styles_path = styles_target.value_or(AbsPath("/xl/styles.xml"));
  pugi::xml_node styles_root;
  if (styles_target.has_value() || m_files->is_file(styles_path)) {
    styles_root = parse_xml_(styles_path).first.document_element();
    m_written_parts.push_back(styles_path);
  } else {
    styles_root = create_styles_();
  }

  for (pugi::xml_node sheet_node :
       workbook_xml.document_element().child("sheets").children("sheet")) {
    const char *id = sheet_node.attribute("r:id").value();
    const AbsPath sheet_path =
        resolve_part_path(workbook_path, workbook_relations.at(id));
    const auto [sheet_xml, sheet_relationships] = parse_xml_(sheet_path);
    m_written_parts.push_back(sheet_path);

    if (const pugi::xml_node drawing =
            sheet_xml.document_element().child("drawing")) {
      const AbsPath drawing_path = resolve_part_path(
          sheet_path,
          sheet_relationships.at(drawing.attribute("r:id").value()));
      parse_xml_(drawing_path);
    }
  }

  const AbsPath shared_strings_path =
      parse_relationship_target(*m_files, workbook_path, "sharedStrings")
          .value_or(AbsPath("/xl/sharedStrings.xml"));
  if (m_files->is_file(shared_strings_path)) {
    const auto [shared_strings_xml, _] = parse_xml_(shared_strings_path);
    for (const pugi::xml_node shared_string :
         shared_strings_xml.document_element().children("si")) {
      m_shared_strings.push_back(shared_string);
    }
  }

  pugi::xml_node theme_root;
  if (const std::optional<AbsPath> theme_path =
          parse_relationship_target(*m_files, workbook_path, "theme");
      theme_path.has_value() && m_files->is_file(*theme_path)) {
    theme_root = parse_xml_(*theme_path).first.document_element();
  }
  m_style_registry = StyleRegistry(styles_root, theme_root);

  const ParseContext parse_context(workbook_path, workbook_relations,
                                   m_xml_documents_and_relations,
                                   m_shared_strings);
  m_root_element = parse_tree(m_element_registry, parse_context,
                              workbook_xml.document_element());

  set_adapters_(create_adapters(*this, m_element_registry));
}

const ElementRegistry &Document::element_registry() const {
  return m_element_registry;
}

const StyleRegistry &Document::style_registry() const {
  return m_style_registry;
}

StyleRegistry &Document::style_registry() { return m_style_registry; }

number_format::Epoch Document::epoch() const { return m_epoch; }

std::vector<formula::Name> Document::formula_names() const {
  std::vector<formula::Name> result;
  // ECMA-376 18.2.5: a name local to a sheet states its index among them
  for (const pugi::xml_node name :
       workbook().child("definedNames").children("definedName")) {
    std::optional<std::uint32_t> sheet;
    if (const pugi::xml_attribute local = name.attribute("localSheetId")) {
      sheet = local.as_uint();
    }
    result.push_back(formula::Name{name.attribute("name").value(), sheet,
                                   name.text().get()});
  }
  return result;
}

std::vector<formula::ExternalSheet> Document::formula_external_sheets() const {
  std::vector<formula::ExternalSheet> result;
  const AbsPath workbook_path("/xl/workbook.xml");
  const Relations &relations = relations_of(workbook_path);
  // ECMA-376 18.2.9: a formula names a book by its place among them, from 1
  std::uint32_t index = 0;
  for (const pugi::xml_node reference :
       workbook().child("externalReferences").children("externalReference")) {
    ++index;
    const auto target = relations.find(reference.attribute("r:id").value());
    if (target == relations.end()) {
      continue;
    }
    const std::optional<AbsPath> path = [&]() -> std::optional<AbsPath> {
      try {
        return resolve_part_path(workbook_path, target->second);
      } catch (const std::invalid_argument &) {
        return std::nullopt;
      }
    }();
    if (!path.has_value() || !m_files->is_file(*path)) {
      continue;
    }
    // ECMA-376 18.14.7: the sheet names, and per sheet the cells it caches
    const pugi::xml_document part = parse_part(*m_files, *path);
    const pugi::xml_node book =
        part.child("externalLink").child("externalBook");
    std::vector<std::string> names;
    for (const pugi::xml_node name : book.child("sheetNames").children()) {
      names.emplace_back(name.attribute("val").value());
    }
    for (const pugi::xml_node data :
         book.child("sheetDataSet").children("sheetData")) {
      const std::uint32_t sheet = data.attribute("sheetId").as_uint();
      if (sheet >= names.size()) {
        continue;
      }
      formula::ExternalSheet copy{std::to_string(index), names[sheet], {}};
      // a cell this cannot read drops the copy, so nothing reads it as empty
      bool readable = true;
      for (const pugi::xml_node row : data.children("row")) {
        for (const pugi::xml_node cell : row.children("cell")) {
          if (!cell.attribute("r")) {
            readable = false;
            continue;
          }
          const pugi::xml_node v = cell.child("v");
          if (!v) {
            continue; // an empty cell
          }
          const std::string_view type = cell.attribute("t").value();
          std::optional<formula::Value> read;
          if (type == "str") {
            read = formula::Value{std::string(v.text().get())};
          } else if (type == "b") {
            read = formula::Value{std::string_view(v.text().get()) == "1"};
          } else if (type == "e") {
            if (const std::optional<formula::ErrorType> error =
                    formula::error_of_text(v.text().get())) {
              read = formula::Value{*error};
            }
          } else if (type.empty() || type == "n") {
            read = formula::Value{v.text().as_double()};
          }
          if (!read.has_value()) {
            readable = false;
            continue;
          }
          copy.cells.emplace_back(TablePosition(cell.attribute("r").value()),
                                  std::move(*read));
        }
      }
      if (readable) {
        result.push_back(std::move(copy));
      }
    }
  }
  return result;
}

formula::Settings Document::formula_settings() const {
  formula::Settings result{.epoch = m_epoch};
  // ECMA-376 18.2.2 `calcPr`
  if (const pugi::xml_node calculation = workbook().child("calcPr");
      calculation.attribute("iterate").as_bool()) {
    result.iteration = formula::Iteration{
        calculation.attribute("iterateCount").as_uint(100),
        calculation.attribute("iterateDelta").as_double(0.001)};
  }
  return result;
}

pugi::xml_node Document::workbook() const {
  return m_xml_documents_and_relations.at(AbsPath("/xl/workbook.xml"))
      .first.document_element();
}

pugi::xml_node Document::part(const AbsPath &path) {
  const auto parsed = m_xml_documents_and_relations.find(path);
  if (std::ranges::contains(m_dropped_parts, path) ||
      (parsed == m_xml_documents_and_relations.end() &&
       !m_files->is_file(path))) {
    return {};
  }
  const pugi::xml_node root = parsed != m_xml_documents_and_relations.end()
                                  ? parsed->second.first.document_element()
                                  : parse_xml_(path).first.document_element();
  // after the parse, so a part that does not parse is never written
  if (!std::ranges::contains(m_written_parts, path)) {
    m_written_parts.push_back(path);
  }
  return root;
}

std::vector<pugi::xml_node>
Document::related_parts(const AbsPath &origin, const std::string_view type) {
  std::vector<pugi::xml_node> result;
  for (const AbsPath &path :
       parse_relationship_targets(*m_files, origin, type)) {
    if (const pugi::xml_node root = part(path)) {
      result.push_back(root);
    }
  }
  return result;
}

const Relations &Document::relations_of(const AbsPath &path) const {
  return m_xml_documents_and_relations.at(path).second;
}

pugi::xml_node Document::related_part(const AbsPath &origin,
                                      const std::string_view type) {
  const std::optional<AbsPath> path =
      parse_relationship_target(*m_files, origin, type);
  return path.has_value() ? part(*path) : pugi::xml_node();
}

void Document::drop_empty_calc_chain() {
  const AbsPath workbook_path("/xl/workbook.xml");
  const std::optional<AbsPath> path =
      parse_relationship_target(*m_files, workbook_path, "calcChain");
  if (!path.has_value()) {
    return;
  }
  if (const pugi::xml_node chain = part(*path); !chain || chain.child("c")) {
    return;
  }
  std::erase(m_written_parts, *path);
  m_xml_documents_and_relations.erase(*path);
  m_dropped_parts.push_back(*path);

  const auto leads_to_chain = [&](const pugi::xml_node relationship) {
    if (std::string_view(relationship.attribute("TargetMode").value()) ==
        "External") {
      return false;
    }
    try {
      return resolve_part_path(workbook_path,
                               relationship.attribute("Target").value()) ==
             *path;
    } catch (const std::invalid_argument &) {
      return false;
    }
  };
  pugi::xml_node relationships = part(AbsPath("/xl/_rels/workbook.xml.rels"));
  for (pugi::xml_node relationship = relationships.child("Relationship");
       relationship;) {
    const pugi::xml_node next = relationship.next_sibling("Relationship");
    if (leads_to_chain(relationship)) {
      relationships.remove_child(relationship);
    }
    relationship = next;
  }
  pugi::xml_node types = part(AbsPath("/[Content_Types].xml"));
  types.remove_child(types.find_child_by_attribute("Override", "PartName",
                                                   path->string().c_str()));
}

ElementIdentifier Document::insert_sheet(const std::uint32_t index,
                                         const std::string &name) {
  const AbsPath workbook_path("/xl/workbook.xml");
  pugi::xml_node relationships = part(AbsPath("/xl/_rels/workbook.xml.rels"));
  pugi::xml_node types = part(AbsPath("/[Content_Types].xml"));
  if (!relationships || !types) {
    throw UnsupportedOperation();
  }

  std::string target;
  AbsPath sheet_path("/");
  for (std::uint32_t number = 1;; ++number) {
    target = fmt::format("worksheets/sheet{}.xml", number);
    sheet_path = resolve_part_path(workbook_path, target);
    if (!m_files->is_file(sheet_path) &&
        !m_xml_documents_and_relations.contains(sheet_path)) {
      break;
    }
  }
  auto &[sheet_xml, sheet_relations] =
      m_xml_documents_and_relations[sheet_path];
  sheet_xml.load_string(
      R"(<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
      R"(<dimension ref="A1"/><sheetViews><sheetView workbookViewId="0"/></sheetViews>)"
      R"(<sheetFormatPr defaultRowHeight="15"/><sheetData/>)"
      R"(<pageMargins left="0.7" right="0.7" top="0.75" bottom="0.75" header="0.3" footer="0.3"/>)"
      R"(</worksheet>)");
  m_written_parts.push_back(sheet_path);

  std::string id;
  for (std::uint32_t number = 1;; ++number) {
    id = fmt::format("rId{}", number);
    // a removed sheet comes back under the id it had
    if (!relationships.find_child_by_attribute("Relationship", "Id",
                                               id.c_str()) &&
        !std::ranges::contains(m_removed_sheets, id,
                               &RemovedSheet::relationship_id)) {
      break;
    }
  }
  pugi::xml_node relationship = relationships.append_child("Relationship");
  relationship.append_attribute("Id").set_value(id.c_str());
  relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "worksheet");
  relationship.append_attribute("Target").set_value(target.c_str());
  m_xml_documents_and_relations.at(workbook_path).second[id] = target;

  pugi::xml_node type = types.append_child("Override");
  type.append_attribute("PartName").set_value(sheet_path.string().c_str());
  type.append_attribute("ContentType")
      .set_value("application/vnd.openxmlformats-officedocument.spreadsheetml."
                 "worksheet+xml");

  // ECMA-376 18.2.19: `sheetId` is unique and need not follow the order
  pugi::xml_node sheets = workbook().child("sheets");
  std::uint32_t sheet_id = 0;
  std::vector<pugi::xml_node> entries;
  for (const pugi::xml_node entry : sheets.children("sheet")) {
    sheet_id = std::max(sheet_id, entry.attribute("sheetId").as_uint());
    entries.push_back(entry);
  }
  for (const RemovedSheet &removed : m_removed_sheets) {
    sheet_id = std::max(
        sheet_id, removed.parked.child("sheet").attribute("sheetId").as_uint());
  }
  pugi::xml_node entry =
      index < entries.size()
          ? sheets.insert_child_before("sheet", entries[index])
          : sheets.append_child("sheet");
  entry.append_attribute("name").set_value(name.c_str());
  entry.append_attribute("sheetId").set_value(sheet_id + 1);
  entry.append_attribute("r:id").set_value(id.c_str());

  renumber_sheets_(std::nullopt, index);

  const ParseContext context(sheet_path, sheet_relations,
                             m_xml_documents_and_relations, m_shared_strings);
  const ElementIdentifier sheet =
      parse_tree(m_element_registry, context, sheet_xml.document_element());
  m_element_registry.sheet_element_at(sheet).name = name;

  ElementIdentifier before =
      m_element_registry.element_at(m_root_element).first_child_id;
  for (std::uint32_t i = 0; i < index && before != null_element_id; ++i) {
    before = m_element_registry.element_at(before).next_sibling_id;
  }
  if (before != null_element_id) {
    m_element_registry.insert_sibling_before(before, sheet);
  } else {
    m_element_registry.append_child(m_root_element, sheet);
  }

  return sheet;
}

void Document::renumber_sheets_(const std::optional<std::uint32_t> from,
                                const std::optional<std::uint32_t> to) {
  // ECMA-376 18.2.5 `localSheetId`, 18.2.30 `activeTab` and `firstSheet`
  const auto map =
      [&](const std::uint32_t position) -> std::optional<std::uint32_t> {
    if (position == from) {
      return to;
    }
    const std::uint32_t taken =
        from.has_value() && position > *from ? position - 1 : position;
    return to.has_value() && taken >= *to ? taken + 1 : taken;
  };
  pugi::xml_node names = workbook().child("definedNames");
  for (pugi::xml_node name = names.child("definedName"); name;) {
    const pugi::xml_node next = name.next_sibling("definedName");
    if (pugi::xml_attribute local = name.attribute("localSheetId")) {
      if (const std::optional<std::uint32_t> moved = map(local.as_uint())) {
        local.set_value(*moved);
      } else {
        names.remove_child(name);
      }
    }
    name = next;
  }
  if (names && !names.child("definedName")) {
    workbook().remove_child(names);
  }
  const auto count = static_cast<std::uint32_t>(
      std::ranges::distance(workbook().child("sheets").children("sheet")));
  for (const pugi::xml_node view :
       workbook().child("bookViews").children("workbookView")) {
    for (const char *attribute : {"activeTab", "firstSheet"}) {
      if (pugi::xml_attribute position = view.attribute(attribute)) {
        // the view of a sheet that goes falls to the one taking its place
        const std::uint32_t old = position.as_uint();
        const std::uint32_t moved = map(old).value_or(old);
        position.set_value(count == 0 ? 0 : std::min(moved, count - 1));
      }
    }
  }
}

void Document::remove_sheet(const ElementIdentifier sheet,
                            const std::uint32_t index,
                            const std::string &name) {
  const AbsPath workbook_path("/xl/workbook.xml");
  pugi::xml_node relationships = part(AbsPath("/xl/_rels/workbook.xml.rels"));
  pugi::xml_node types = part(AbsPath("/[Content_Types].xml"));
  pugi::xml_node sheets = workbook().child("sheets");
  pugi::xml_node entry = sheets.child("sheet");
  for (std::uint32_t i = 0; i < index && entry; ++i) {
    entry = entry.next_sibling("sheet");
  }
  if (!relationships || !types || !entry) {
    throw UnsupportedOperation();
  }

  RemovedSheet removed;
  removed.sheet = sheet;
  removed.name = name;
  removed.sheet_id = entry.attribute("sheetId").value();
  removed.relationship_id = entry.attribute("r:id").value();
  removed.index = index;
  Relations &workbook_relations =
      m_xml_documents_and_relations.at(workbook_path).second;
  removed.target = workbook_relations.at(removed.relationship_id);
  removed.path = resolve_part_path(workbook_path, removed.target);

  // aside in the parking of each part, which no save writes
  removed.parked = xml::parking_of(entry).append_child("odr:sheet");
  removed.parked.append_move(entry);
  for (pugi::xml_node local :
       workbook().child("definedNames").children("definedName")) {
    if (local.attribute("localSheetId") &&
        local.attribute("localSheetId").as_uint() == index) {
      removed.parked.append_copy(local);
    }
  }
  removed.relationship =
      xml::parking_of(relationships)
          .append_move(relationships.find_child_by_attribute(
              "Relationship", "Id", removed.relationship_id.c_str()));
  removed.content_type =
      xml::parking_of(types).append_move(types.find_child_by_attribute(
          "Override", "PartName", removed.path.string().c_str()));
  workbook_relations.erase(removed.relationship_id);

  // the dom stays, because the registry holds nodes in it
  for (const AbsPath &path : {removed.path, relationships_path(removed.path)}) {
    if (std::erase(m_written_parts, path) > 0) {
      removed.written.push_back(path);
    }
    if (m_files->is_file(path)) {
      m_dropped_parts.push_back(path);
    }
  }

  renumber_sheets_(index, std::nullopt);
  m_element_registry.park(sheet);
  m_removed_sheets.push_back(std::move(removed));
}

void Document::restore_sheet(const ElementIdentifier sheet) {
  const auto found =
      std::ranges::find(m_removed_sheets, sheet, &RemovedSheet::sheet);
  if (found == m_removed_sheets.end()) {
    throw std::invalid_argument("sheet " + std::to_string(sheet) +
                                " was not removed");
  }
  for (const pugi::xml_node entry :
       workbook().child("sheets").children("sheet")) {
    if (util::string::equals_ignore_case(entry.attribute("name").value(),
                                         found->name)) {
      throw std::invalid_argument("a sheet is named " + found->name +
                                  " by now");
    }
  }
  m_element_registry.unpark(sheet);
  RemovedSheet removed = std::move(*found);
  m_removed_sheets.erase(found);

  // where the registry put it back, which sheets removed or moved since
  // decide
  std::uint32_t index = 0;
  for (ElementIdentifier id =
           m_element_registry.element_at(m_root_element).first_child_id;
       id != sheet; id = m_element_registry.element_at(id).next_sibling_id) {
    ++index;
  }
  renumber_sheets_(std::nullopt, index);

  pugi::xml_node sheets = workbook().child("sheets");
  pugi::xml_node before = sheets.child("sheet");
  for (std::uint32_t i = 0; i < index && before; ++i) {
    before = before.next_sibling("sheet");
  }
  const pugi::xml_node entry = removed.parked.child("sheet");
  if (before) {
    sheets.insert_move_before(entry, before);
  } else {
    sheets.append_move(entry);
  }
  if (removed.parked.child("definedName")) {
    pugi::xml_node names = workbook().child("definedNames");
    if (!names) {
      // ECMA-376 18.2.27: the names follow the sheets and their references
      pugi::xml_node after = sheets;
      for (const char *preceding : {"functionGroups", "externalReferences"}) {
        if (const pugi::xml_node node = workbook().child(preceding)) {
          after = node;
        }
      }
      names = workbook().insert_child_after("definedNames", after);
    }
    while (const pugi::xml_node local = removed.parked.child("definedName")) {
      local.attribute("localSheetId").set_value(index);
      names.append_move(local);
    }
  }
  removed.parked.parent().remove_child(removed.parked);

  pugi::xml_node relationships = part(AbsPath("/xl/_rels/workbook.xml.rels"));
  relationships.append_move(removed.relationship);
  part(AbsPath("/[Content_Types].xml")).append_move(removed.content_type);
  m_xml_documents_and_relations.at(AbsPath("/xl/workbook.xml"))
      .second.emplace(removed.relationship_id, removed.target);

  for (const AbsPath &path : {removed.path, relationships_path(removed.path)}) {
    std::erase(m_dropped_parts, path);
  }
  m_written_parts.insert(m_written_parts.end(), removed.written.begin(),
                         removed.written.end());
}

void Document::move_sheet(const ElementIdentifier sheet,
                          const std::uint32_t index) {
  pugi::xml_node sheets = workbook().child("sheets");
  std::vector<ElementIdentifier> order;
  for (ElementIdentifier id =
           m_element_registry.element_at(m_root_element).first_child_id;
       id != null_element_id;
       id = m_element_registry.element_at(id).next_sibling_id) {
    order.push_back(id);
  }
  std::vector<pugi::xml_node> entries;
  for (const pugi::xml_node entry : sheets.children("sheet")) {
    entries.push_back(entry);
  }
  const auto found = std::ranges::find(order, sheet);
  if (found == order.end() || order.size() != entries.size()) {
    throw UnsupportedOperation();
  }
  const auto from = static_cast<std::uint32_t>(found - order.begin());
  if (from == index) {
    return;
  }

  const pugi::xml_node moved = entries[from];
  const ElementIdentifier anchor = order[index];
  if (index < from) {
    sheets.insert_move_before(moved, entries[index]);
  } else {
    sheets.insert_move_after(moved, entries[index]);
  }
  m_element_registry.unlink_child(sheet);
  if (index < from) {
    m_element_registry.insert_sibling_before(anchor, sheet);
  } else {
    m_element_registry.insert_sibling_after(anchor, sheet);
  }

  renumber_sheets_(from, index);
}

bool Document::is_editable() const noexcept { return true; }

bool Document::is_savable(const bool encrypted) const noexcept {
  return encrypted || !is_decrypted();
}

namespace {

/// Drops the cached result of each formula cell of @p copy whose formula
/// differs from @p live's, and of the cells sharing such a formula: a reader
/// computes them again rather than show what the old formula gave.
void drop_stale_results(const pugi::xml_node live, const pugi::xml_node copy) {
  const auto drop = [](pugi::xml_node cell) {
    cell.remove_child("v");
    cell.remove_attribute("t");
  };
  std::unordered_set<std::string> shared;
  pugi::xml_node live_row = live.child("sheetData").child("row");
  for (pugi::xml_node row : copy.child("sheetData").children("row")) {
    pugi::xml_node live_cell = live_row.child("c");
    for (pugi::xml_node cell : row.children("c")) {
      const pugi::xml_node formula = cell.child("f");
      if (formula && std::string_view(formula.text().get()) !=
                         live_cell.child("f").text().get()) {
        drop(cell);
        if (std::string_view(formula.attribute("t").value()) == "shared") {
          shared.emplace(formula.attribute("si").value());
        }
      }
      live_cell = live_cell.next_sibling("c");
    }
    live_row = live_row.next_sibling("row");
  }
  if (shared.empty()) {
    return;
  }
  for (pugi::xml_node row : copy.child("sheetData").children("row")) {
    for (pugi::xml_node cell : row.children("c")) {
      if (shared.contains(cell.child("f").attribute("si").value())) {
        drop(cell);
      }
    }
  }
}

} // namespace

std::unordered_map<AbsPath, pugi::xml_document>
Document::without_removed_sheets_() const {
  std::unordered_map<AbsPath, pugi::xml_document> copies;
  if (m_removed_sheets.empty()) {
    return copies;
  }
  const auto copy = [&](const AbsPath &path) {
    auto [it, made] = copies.try_emplace(path);
    if (made) {
      if (const auto parsed = m_xml_documents_and_relations.find(path);
          parsed != m_xml_documents_and_relations.end()) {
        it->second.reset(parsed->second.first);
      } else {
        it->second = parse_part(*m_files, path);
      }
    }
    return it->second.document_element();
  };

  // what can read a sheet: every sheet's cells and tables, and every chart
  std::vector<std::string> names;
  std::vector<NamedWorksheet> worksheets;
  std::vector<NamedWorksheet> tables;
  std::vector<pugi::xml_node> charts;
  // each sheet's dom and its copy
  std::vector<std::pair<pugi::xml_node, pugi::xml_node>> rewritten;
  for (ElementIdentifier id =
           m_element_registry.element_at(m_root_element).first_child_id;
       id != null_element_id;
       id = m_element_registry.element_at(id).next_sibling_id) {
    const std::string &name = m_element_registry.sheet_element_at(id).name;
    const ElementRegistry::ElementRelations &relations =
        *m_element_registry.element_relations(id);
    const pugi::xml_node worksheet = copy(relations.origin);
    rewritten.emplace_back(m_xml_documents_and_relations.at(relations.origin)
                               .first.document_element(),
                           worksheet);
    names.push_back(name);
    worksheets.push_back({.name = name, .node = worksheet});
    for (const AbsPath &table :
         parse_relationship_targets(*m_files, relations.origin, "table")) {
      tables.push_back({.name = name, .node = copy(table)});
    }
    const auto drawing = relations.relations->find(
        worksheet.child("drawing").attribute("r:id").value());
    if (drawing == relations.relations->end()) {
      continue;
    }
    const AbsPath drawing_path =
        resolve_part_path(relations.origin, drawing->second);
    const Relations drawing_relations =
        parse_relationships(*m_files, drawing_path);
    for (const pugi::xpath_node chart :
         copy(drawing_path).select_nodes("//*[local-name()='chart']")) {
      if (const auto target =
              drawing_relations.find(chart.node().attribute("r:id").value());
          target != drawing_relations.end()) {
        charts.push_back(copy(resolve_part_path(drawing_path, target->second)));
      }
    }
  }

  // a sheet inserted under the name of a removed one takes its references
  std::vector<const RemovedSheet *> unreplaced;
  for (const RemovedSheet &removed : m_removed_sheets) {
    if (std::ranges::none_of(names, [&](const std::string &name) {
          return util::string::equals_ignore_case(name, removed.name);
        })) {
      unreplaced.push_back(&removed);
    }
  }

  // a reference over a range of sheets counts them in their order at each
  // removal: the sheets as they were, taken out again one by one
  for (const RemovedSheet *entry : std::views::reverse(unreplaced)) {
    const RemovedSheet &removed = *entry;
    names.insert(names.begin() +
                     std::min<std::ptrdiff_t>(removed.index, std::ssize(names)),
                 removed.name);
  }
  const AbsPath workbook_path("/xl/workbook.xml");
  for (const RemovedSheet *entry : unreplaced) {
    const RemovedSheet &removed = *entry;
    formula::SheetEdit rows{.sheet = removed.name,
                            .count = std::numeric_limits<std::uint32_t>::max(),
                            .insert = false,
                            .sheet_order = names};
    std::erase(names, removed.name);
    formula::SheetEdit columns = rows;
    columns.axis = formula::Axis::column;
    for (const formula::SheetEdit &edit : {rows, columns}) {
      move_workbook_references(copy(workbook_path), worksheets,
                               pugi::xml_node(), removed.sheet_id, edit);
      for (const pugi::xml_node chart : charts) {
        move_chart(chart, edit);
      }
      for (const NamedWorksheet &table : tables) {
        move_table_formulas(table.node, table.name, edit);
      }
    }
  }

  for (const auto &[live, written] : rewritten) {
    drop_stale_results(live, written);
  }

  // the calculation chain names cells that changed; Excel rebuilds it, as
  // `fullCalcOnLoad` asks it to anyway
  if (const std::optional<AbsPath> chain =
          parse_relationship_target(*m_files, workbook_path, "calcChain")) {
    copies[*chain].reset();
    pugi::xml_node relationships = copy(AbsPath("/xl/_rels/workbook.xml.rels"));
    for (pugi::xml_node relationship : relationships.children("Relationship")) {
      if (std::string_view(relationship.attribute("Type").value())
              .ends_with("/calcChain")) {
        relationships.remove_child(relationship);
        break;
      }
    }
    pugi::xml_node types = copy(AbsPath("/[Content_Types].xml"));
    types.remove_child(types.find_child_by_attribute("Override", "PartName",
                                                     chain->string().c_str()));
  }
  return copies;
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
  std::unordered_map<AbsPath, pugi::xml_document> copies =
      without_removed_sheets_();

  // ECMA-376 18.2.2: refresh formulas the evaluator cannot compute.
  const AbsPath workbook_path("/xl/workbook.xml");
  if (auto [it, made] = copies.try_emplace(workbook_path); made) {
    it->second.reset(m_xml_documents_and_relations.at(workbook_path).first);
  }
  pugi::xml_node calc_node =
      calc_pr(copies.at(workbook_path).document_element());
  calc_node.remove_attribute("fullCalcOnLoad");
  calc_node.append_attribute("fullCalcOnLoad").set_value("1");

  // TODO this would decrypt/inflate and encrypt/deflate again
  zip::ZipArchive archive;

  const auto write = [&](const AbsPath &path, const pugi::xml_document &xml) {
    std::ostringstream content;
    // pugixml is never asked to parse the declaration, so it writes none back
    content << R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>)";
    xml::print_document(xml, content);
    archive.insert_file(std::end(archive), path.rebase(AbsPath("/")),
                        std::make_shared<MemoryFile>(content.str()));
  };
  for (const AbsPath &path : m_written_parts) {
    if (!copies.contains(path)) {
      write(path, m_xml_documents_and_relations.at(path).first);
    }
  }
  // a copy without a root is a part the save leaves out
  for (const auto &[path, xml] : copies) {
    if (xml.document_element()) {
      write(path, xml);
    }
  }
  for (auto walker = m_files->file_walker(AbsPath("/")); !walker->end();
       walker->next()) {
    const AbsPath &path = walker->path();
    if (std::ranges::contains(m_written_parts, path) ||
        std::ranges::contains(m_dropped_parts, path) || copies.contains(path)) {
      continue;
    }
    const RelPath relative = path.rebase(AbsPath("/"));
    if (walker->is_directory()) {
      archive.insert_directory(std::end(archive), relative);
    } else {
      archive.insert_file(std::end(archive), relative, m_files->open(path));
    }
  }

  archive.save(out);
}

std::pair<pugi::xml_document &, Relations &>
Document::parse_xml_(const AbsPath &path) {
  pugi::xml_document document = parse_part(*m_files, path);
  Relations relations = parse_relationships(*m_files, path);

  auto [it, _] = m_xml_documents_and_relations.emplace(
      path, std::make_pair(std::move(document), std::move(relations)));
  return {it->second.first, it->second.second};
}

pugi::xml_node Document::ensure_part_(const AbsPath &path, const char *name,
                                      const char *xmlns) {
  if (const pugi::xml_node existing = part(path)) {
    return existing;
  }
  pugi::xml_node root =
      m_xml_documents_and_relations[path].first.append_child(name);
  root.append_attribute("xmlns").set_value(xmlns);
  m_written_parts.push_back(path);
  return root;
}

AbsPath Document::ensure_drawing_(const ElementIdentifier sheet) {
  const AbsPath &sheet_path =
      m_element_registry.element_relations(sheet)->origin;
  Relations &relations = m_xml_documents_and_relations.at(sheet_path).second;
  pugi::xml_node worksheet = m_element_registry.element_at(sheet).node;
  if (const pugi::xml_node drawing = worksheet.child("drawing")) {
    return resolve_part_path(sheet_path,
                             relations.at(drawing.attribute("r:id").value()));
  }
  pugi::xml_node types = part(AbsPath("/[Content_Types].xml"));
  if (!types) {
    throw UnsupportedOperation();
  }

  AbsPath path("/");
  for (std::uint32_t number = 1;; ++number) {
    path = AbsPath(fmt::format("/xl/drawings/drawing{}.xml", number));
    if (!m_files->is_file(path) &&
        !m_xml_documents_and_relations.contains(path)) {
      break;
    }
  }
  declare_drawing_namespaces(
      m_xml_documents_and_relations[path].first.append_child("xdr:wsDr"));
  m_written_parts.push_back(path);
  pugi::xml_node type = types.append_child("Override");
  type.append_attribute("PartName").set_value(path.string().c_str());
  type.append_attribute("ContentType")
      .set_value("application/vnd.openxmlformats-officedocument.drawing+xml");

  std::string id = "odrDrawing";
  while (relations.contains(id)) {
    id += '_';
  }
  const std::string target = path.rebase(sheet_path.parent()).string();
  pugi::xml_node relationship =
      ensure_part_(
          relationships_path(sheet_path), "Relationships",
          "http://schemas.openxmlformats.org/package/2006/relationships")
          .append_child("Relationship");
  relationship.append_attribute("Id").set_value(id.c_str());
  relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "drawing");
  relationship.append_attribute("Target").set_value(target.c_str());
  relations.emplace(id, target);

  // ECMA-376 18.3.1.99 orders the children of a `worksheet`
  static constexpr std::array<std::string_view, 9> after = {
      "legacyDrawing", "legacyDrawingHF", "drawingHF",  "picture", "oleObjects",
      "controls",      "webPublishItems", "tableParts", "extLst"};
  pugi::xml_node next = worksheet.first_child();
  while (next && !std::ranges::contains(after, std::string_view(next.name()))) {
    next = next.next_sibling();
  }
  pugi::xml_node drawing = next ? worksheet.insert_child_before("drawing", next)
                                : worksheet.append_child("drawing");
  declare_namespace(
      drawing, "xmlns:r",
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
  drawing.append_attribute("r:id").set_value(id.c_str());
  return path;
}

ElementIdentifier Document::insert_stroke(const ElementIdentifier sheet,
                                          const abstract::NewStroke &stroke) {
  const AbsPath path = ensure_drawing_(sheet);
  pugi::xml_node drawing = part(path);
  std::uint32_t shape_id = 2;
  for (const pugi::xpath_node properties :
       drawing.select_nodes(".//*[local-name()='cNvPr']")) {
    shape_id =
        std::max(shape_id, properties.node().attribute("id").as_uint() + 1);
  }

  pugi::xml_node anchor = drawing.append_child("xdr:absoluteAnchor");
  declare_drawing_namespaces(anchor);
  const StrokeOutline outline = stroke_outline(stroke.points, emus_per_point);
  pugi::xml_node position = anchor.append_child("xdr:pos");
  position.append_attribute("x").set_value(outline.x);
  position.append_attribute("y").set_value(outline.y);
  pugi::xml_node extent = anchor.append_child("xdr:ext");
  extent.append_attribute("cx").set_value(outline.width);
  extent.append_attribute("cy").set_value(outline.height);

  pugi::xml_node shape = anchor.append_child("xdr:sp");
  pugi::xml_node non_visual = shape.append_child("xdr:nvSpPr");
  pugi::xml_node name = non_visual.append_child("xdr:cNvPr");
  name.append_attribute("id").set_value(shape_id);
  name.append_attribute("name").set_value(
      fmt::format("Freeform {}", shape_id - 1).c_str());
  non_visual.append_child("xdr:cNvSpPr");
  pugi::xml_node properties = shape.append_child("xdr:spPr");
  write_transform(properties, outline.x, outline.y, outline.width,
                  outline.height);
  write_stroke(properties, outline, stroke);
  anchor.append_child("xdr:clientData");

  const ParseContext context(path, relations_of(path),
                             m_xml_documents_and_relations, m_shared_strings);
  const ElementIdentifier frame =
      parse_tree(m_element_registry, context, anchor);
  m_element_registry.append_child(sheet, frame);
  return frame;
}

pugi::xml_node Document::create_styles_() {
  const pugi::xml_node styles =
      ensure_part_(AbsPath("/xl/styles.xml"), "styleSheet",
                   "http://schemas.openxmlformats.org/spreadsheetml/2006/main");
  pugi::xml_node relationships = ensure_part_(
      AbsPath("/xl/_rels/workbook.xml.rels"), "Relationships",
      "http://schemas.openxmlformats.org/package/2006/relationships");
  std::string id = "odrStyles";
  while (relationships.find_child_by_attribute("Id", id.c_str())) {
    id += '_';
  }
  pugi::xml_node relationship = relationships.append_child("Relationship");
  relationship.append_attribute("Id").set_value(id.c_str());
  relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "styles");
  relationship.append_attribute("Target").set_value("styles.xml");
  pugi::xml_node types = ensure_part_(
      AbsPath("/[Content_Types].xml"), "Types",
      "http://schemas.openxmlformats.org/package/2006/content-types");
  pugi::xml_node type =
      types.find_child_by_attribute("Override", "PartName", "/xl/styles.xml");
  if (!type) {
    type = types.append_child("Override");
    type.append_attribute("PartName").set_value("/xl/styles.xml");
  }
  xml::set_attribute(
      type, "ContentType",
      "application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml");
  return styles;
}

namespace {

/// Whether a cell draws something on its own: a border or a visible fill.
bool draws(const TableCellStyle &style) {
  const DirectionalStyle<std::string> &border = style.border;
  return (style.background_color.has_value() &&
          style.background_color->alpha != 0) ||
         border.top.has_value() || border.right.has_value() ||
         border.bottom.has_value() || border.left.has_value();
}

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::SheetView, abstract::SheetCellView,
    abstract::LineBreakView, abstract::ParagraphView, abstract::SpanView,
    abstract::TextView, abstract::LinkView, abstract::FrameView,
    abstract::ImageView, abstract::SheetEditor>;

class ElementAdapter final : public AdapterBase,
                             public abstract::SpreadsheetView,
                             public abstract::SpreadsheetEditor {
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
  [[nodiscard]] std::vector<formula::ExternalSheet>
  spreadsheet_external_sheets() const override {
    return m_document->formula_external_sheets();
  }

  [[nodiscard]] ElementIdentifier
  spreadsheet_insert_sheet(const std::uint32_t index,
                           const std::string &name) override {
    const ElementIdentifier sheet = m_document->insert_sheet(index, name);
    // a formula naming the sheet resolves now, and a sheet range may span it
    m_edits.note_moved();
    return sheet;
  }

  /// Those holding a table or a pivot table, and those a pivot cache reads.
  /// Reads the file, not `related_parts`, which marks a part as written. Every
  /// sheet where a part does not parse.
  [[nodiscard]] std::vector<ElementIdentifier>
  spreadsheet_kept_sheets() const override {
    std::vector<ElementIdentifier> all;
    std::vector<ElementIdentifier> result;
    for (ElementIdentifier id = element_first_child(m_document->root_element());
         id != null_element_id; id = element_next_sibling(id)) {
      all.push_back(id);
    }
    try {
      const std::shared_ptr<abstract::ReadableFilesystem> files =
          m_document->as_filesystem();
      std::vector<pugi::xml_document> caches;
      for (const AbsPath &path : parse_relationship_targets(
               *files, AbsPath("/xl/workbook.xml"), "pivotCacheDefinition")) {
        caches.push_back(parse_part(*files, path));
      }
      for (const ElementIdentifier id : all) {
        const formula::SheetEdit rows{
            .sheet = m_registry->sheet_element_at(id).name,
            .count = std::numeric_limits<std::uint32_t>::max(),
            .insert = false};
        if (get_node(id).child("tableParts").child("tablePart") ||
            !parse_relationship_targets(
                 *files, m_registry->element_relations(id)->origin,
                 "pivotTable")
                 .empty() ||
            std::ranges::any_of(caches, [&](const pugi::xml_document &cache) {
              return loses_pivot_source(cache.document_element(), rows);
            })) {
          result.push_back(id);
        }
      }
    } catch (const std::exception &) {
      return all;
    }
    return result;
  }

  /// A frame can be removed; cells are edited by position.
  [[nodiscard]] bool
  element_is_editable(const ElementIdentifier element_id) const override {
    return element_type(element_id) == ElementType::frame;
  }

  /// References to the sheet stay as written and read `#REF!` while it is
  /// gone; `save` writes them so, as the rewrite of a delete of every row,
  /// then of every column. A sheet holding a table or a pivot table, or one
  /// a pivot cache reads, is refused: what names them is not rewritten.
  void element_remove(const ElementIdentifier element_id) override {
    if (element_type(element_id) == ElementType::frame) {
      std::ignore =
          m_document->part(m_registry->element_relations(element_id)->origin);
      xml::TreeEditor(*m_registry).remove(element_id);
      return;
    }
    if (element_type(element_id) != ElementType::sheet) {
      throw UnsupportedOperation();
    }
    // decided before anything is written
    const std::vector<ElementIdentifier> kept = spreadsheet_kept_sheets();
    if (std::ranges::contains(kept, element_id)) {
      throw UnsupportedOperation();
    }
    // what the save rewrites must parse
    const Readers readers = readers_of(element_id);
    const auto index = static_cast<std::uint32_t>(
        std::ranges::find(readers.sheet_ids, element_id) -
        readers.sheet_ids.begin());
    m_document->remove_sheet(element_id, index,
                             m_registry->sheet_element_at(element_id).name);
    m_edits.note_moved();
  }

  ElementIdentifier
  element_restore(const ElementIdentifier element_id) override {
    if (m_registry->parked_type(element_id) == ElementType::frame) {
      return xml::TreeEditor(*m_registry).restore(element_id);
    }
    m_document->restore_sheet(element_id);
    m_edits.note_moved();
    return element_id;
  }

  void spreadsheet_move_sheet(const ElementIdentifier sheet,
                              const std::uint32_t index) override {
    m_document->move_sheet(sheet, index);
    m_edits.note_moved();
  }
  ElementIdentifier
  spreadsheet_insert_stroke(const ElementIdentifier sheet,
                            const abstract::NewStroke &stroke) override {
    return m_document->insert_stroke(sheet, stroke);
  }

  [[nodiscard]] std::string
  sheet_name(const ElementIdentifier element_id) const override {
    return m_registry->sheet_element_at(element_id).name;
  }
  /// TODO `pageSetup` is not read; a column width here is a `ch` either way.
  [[nodiscard]] PageLayout sheet_page_layout(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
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
    for (const auto &[position, cell] :
         m_registry->sheet_element_at(element_id).cells) {
      if (position.row >= limit.rows || position.column >= limit.columns) {
        continue;
      }
      // an empty cell still counts where its border or fill draws something
      if (!cell.node.first_child() &&
          !draws(sheet_cell_style(element_id, position.column, position.row))) {
        continue;
      }
      const ElementRegistry::SheetCell &element =
          m_registry->sheet_cell_element_at(cell.element_id);
      if (element.is_covered) {
        continue;
      }
      const auto end_row = static_cast<std::uint32_t>(std::min<std::uint64_t>(
          std::uint64_t{position.row} + element.span.rows, limit.rows));
      const auto end_column =
          static_cast<std::uint32_t>(std::min<std::uint64_t>(
              std::uint64_t{position.column} + element.span.columns,
              limit.columns));
      result.rows = std::max(result.rows, end_row);
      result.columns = std::max(result.columns, end_column);
    }
    return result;
  }
  [[nodiscard]] ElementIdentifier
  sheet_cell(const ElementIdentifier element_id, const std::uint32_t column,
             const std::uint32_t row) const override {
    const ElementRegistry::Sheet &sheet_element =
        m_registry->sheet_element_at(element_id);
    if (const ElementRegistry::Sheet::Cell *cell =
            sheet_element.cell(column, row);
        cell != nullptr) {
      return cell->element_id;
    }
    return {};
  }
  [[nodiscard]] ElementIdentifier
  sheet_first_shape(const ElementIdentifier element_id) const override {
    return m_registry->sheet_element_at(element_id).first_shape_id;
  }
  /// The cell map, not the grid `dimension` claims: a sheet states a `c` for
  /// every cell it holds.
  void sheet_visit_formulas(
      const ElementIdentifier element_id,
      const abstract::SheetFormulaVisitor &visitor) const override {
    for (const auto &[position, cell] :
         m_registry->sheet_element_at(element_id).cells) {
      if (const pugi::xml_node formula = cell.node.child("f")) {
        const std::optional<TableDimensions> span = array_span_of(formula);
        visitor(position.column, position.row,
                span.value_or(TableDimensions(1, 1)), span.has_value(),
                formula_expression(cell.element_id, formula));
      }
    }
  }
  bool
  sheet_visit_cells(const ElementIdentifier element_id,
                    const abstract::SheetCellVisitor &visitor) const override {
    for (const auto &[position, cell] :
         m_registry->sheet_element_at(element_id).cells) {
      visitor(position.column, position.row, TableDimensions(1, 1),
              cell.element_id);
    }
    return true;
  }
  /// ECMA-376 18.3.1.4: a cell states its value as `v`, or as the text under
  /// `is` with `t="inlineStr"`. A literal string goes inline - rewriting the
  /// shared entry would rewrite every other cell indexing it.
  void sheet_set_cell(const ElementIdentifier element_id,
                      const std::uint32_t column, const std::uint32_t row,
                      const CellValue &value) override {
    if (value.type() == ValueType::error ||
        ((value.type() == ValueType::date || value.type() == ValueType::time) &&
         !value.has_number())) {
      throw UnsupportedOperation(); // no form to write it in
    }
    if (value.has_formula() &&
        !formula::parse(value.formula(), formula::Syntax::ooxml).has_value()) {
      throw UnsupportedOperation();
    }
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(element_id);
    const ElementRegistry::Sheet::Cell *cell = sheet.cell(column, row);

    ElementIdentifier cell_id = null_element_id;
    if (cell == nullptr) {
      // the file spells no `c` here, so there is nothing to refuse
      cell_id = insert_cell(element_id, column, row);
    } else {
      cell_id = cell->element_id;
      if (m_registry->sheet_cell_element_at(cell_id).is_covered) {
        throw UnsupportedOperation(); // the anchor of the merge answers for it
      }
      // ECMA-376 18.3.1.40: the members of a shared group and the cells of an
      // array read their expression from this one
      if (const pugi::xml_node formula = cell->node.child("f");
          formula && formula.attribute("ref")) {
        throw UnsupportedOperation();
      }
    }

    pugi::xml_node node = get_node(cell_id);
    const bool had_formula = !node.child("f").empty();

    m_registry->invalidate_children(cell_id);
    node.remove_children();
    node.remove_attribute("t");

    switch (value.type()) {
    case ValueType::unknown:
      break;
    case ValueType::string: {
      if (value.has_formula()) {
        write_result(cell_id, value);
      } else {
        node.append_attribute("t").set_value("inlineStr");
        pugi::xml_node text_node = node.append_child("is").append_child("t");
        // the text is written verbatim, so a leading space in one has to
        // survive
        text_node.append_attribute("xml:space").set_value("preserve");
        text_node.text().set(value.has_text() ? value.text().c_str() : "");
        const auto &[text_id, unused1, unused2] =
            m_registry->create_text_element(text_node, text_node);
        m_registry->append_child(cell_id, text_id);
      }
      // Excel shows a line break only in a cell that wraps
      if (value.has_text() && value.text().contains('\n') &&
          !sheet_cell_style(element_id, column, row)
               .wrap_text.value_or(false)) {
        TableCellStyle wraps;
        wraps.wrap_text = true;
        sheet_set_cell_style(element_id, column, row, wraps, {});
      }
    } break;
    case ValueType::float_number: {
      // `t` defaults to "n"; the number format, not a stored string, is
      // what shows the number, so `value.text()` has nowhere to go
      const pugi::xml_node value_node = node.append_child("v");
      value_node.text().set(fmt::format("{}", value.number()).c_str());
      const auto &[text_id, unused1, unused2] =
          m_registry->create_text_element(value_node, value_node);
      m_registry->append_child(cell_id, text_id);
    } break;
    case ValueType::boolean: {
      node.append_attribute("t").set_value("b");
      const pugi::xml_node value_node = node.append_child("v");
      value_node.text().set(value.has_number() && value.number() != 0 ? "1"
                                                                      : "0");
      const auto &[text_id, unused1, unused2] =
          m_registry->create_text_element(value_node, value_node);
      m_registry->append_child(cell_id, text_id);
    } break;
    case ValueType::date:
    case ValueType::time: {
      const pugi::xml_node value_node = node.append_child("v");
      // a time is a duration, which no epoch moves
      value_node.text().set(
          fmt::format("{}", value.type() == ValueType::time
                                ? value.number()
                                : number_format::serial_from_days(
                                      value.number(), m_document->epoch()))
              .c_str());
      const auto &[text_id, unused1, unused2] =
          m_registry->create_text_element(value_node, value_node);
      m_registry->append_child(cell_id, text_id);
      // a date typed into a cell of a number format gets a date format, as
      // Excel gives it one: 14, 20, 21, 22 or 46 of ECMA-376 18.8.30
      if (number_format_of(cell_id).category() ==
          number_format::Category::number) {
        const std::int64_t seconds =
            std::llround(std::fmod(std::abs(value.number()), 1) * 86400);
        const std::uint32_t id = value.type() == ValueType::time
                                     ? (std::abs(value.number()) >= 1 ? 46
                                        : seconds % 60 != 0           ? 21
                                                                      : 20)
                                 : seconds % 86400 != 0 ? 22
                                                        : 14;
        restyle_cell(node,
                     shown_format(node, m_registry->sheet_element_at(element_id)
                                            .column_node(column)),
                     {}, {}, id);
      }
    } break;
    case ValueType::error:
      throw UnsupportedOperation(); // refused above
    }
    if (value.has_formula()) {
      // ahead of the result, which a recalculation writes
      node.prepend_child("f").text().set(
          std::string(formula::strip_prefix(value.formula())).c_str());
    } else if (had_formula) {
      drop_calc_chain_entry(
          m_document->related_part(AbsPath("/xl/workbook.xml"), "calcChain"),
          sheet_id_of(element_id), TablePosition(column, row));
      m_document->drop_empty_calc_chain();
    }
    m_edits.note_written(element_id, TablePosition(column, row));
    if (had_formula || value.has_formula()) {
      m_edits.note_formula_changed();
    }
  }

  /// The `sheetId` the workbook gives the sheet @p element_id.
  [[nodiscard]] std::string
  sheet_id_of(const ElementIdentifier element_id) const {
    pugi::xml_node entry =
        m_document->workbook().child("sheets").child("sheet");
    for (ElementIdentifier id = element_first_child(m_document->root_element());
         id != null_element_id && entry; id = element_next_sibling(id)) {
      if (id == element_id) {
        return entry.attribute("sheetId").value();
      }
      entry = entry.next_sibling("sheet");
    }
    return {};
  }

  /// ECMA-376 18.3.1.4: the result is `v` after the `f`, typed by `t`: `str`
  /// for a text, `b` for a boolean, `e` for an error.
  void sheet_set_result(const ElementIdentifier element_id,
                        const std::uint32_t column, const std::uint32_t row,
                        const CellValue &result) override {
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);
    if (cell == nullptr || !cell->node.child("f")) {
      throw UnsupportedOperation();
    }
    write_result(cell->element_id, result);
  }

  void sheet_set_array_result(const ElementIdentifier element_id,
                              const std::uint32_t column,
                              const std::uint32_t row,
                              const CellValue &result) override {
    const ElementRegistry::Sheet::Cell *cell =
        m_registry->sheet_element_at(element_id).cell(column, row);
    if (cell == nullptr || cell->element_id == null_element_id ||
        cell->node.child("f")) {
      throw UnsupportedOperation();
    }
    write_result(cell->element_id, result);
  }

  /// ECMA-376 18.3.1.96 `v`: what a formula computes for the cell. A stale
  /// result stays, as every save sets `fullCalcOnLoad`.
  void write_result(const ElementIdentifier cell_id, const CellValue &result) {
    if (result.type() == ValueType::unknown) {
      return;
    }
    pugi::xml_node node = get_node(cell_id);
    m_registry->invalidate_children(cell_id);
    for (const char *stated : {"v", "is"}) {
      while (const pugi::xml_node child = node.child(stated)) {
        node.remove_child(child);
      }
    }
    node.remove_attribute("t");

    std::string text;
    switch (result.type()) {
    case ValueType::float_number:
    case ValueType::date:
    case ValueType::time:
      text = fmt::format("{}", result.number());
      break;
    case ValueType::string:
      node.append_attribute("t").set_value("str");
      text = result.has_text() ? result.text() : "";
      break;
    case ValueType::boolean:
      node.append_attribute("t").set_value("b");
      text = result.has_number() && result.number() != 0 ? "1" : "0";
      break;
    case ValueType::error:
      node.append_attribute("t").set_value("e");
      text = result.has_text() ? result.text() : "#VALUE!";
      break;
    case ValueType::unknown:
      break;
    }
    // ECMA-376 18.3.1.4: `v` follows `f`, where the cell states one
    const pugi::xml_node value_node =
        node.child("f") ? node.insert_child_after("v", node.child("f"))
                        : node.prepend_child("v");
    value_node.text().set(text.c_str());
    const auto &[text_id, unused1, unused2] =
        m_registry->create_text_element(value_node, value_node);
    m_registry->append_child(cell_id, text_id);
  }

  /// TODO a sheet carries no style of its own here; `sheetFormatPr` (default
  /// row height and column width) is not read.
  [[nodiscard]] TableStyle sheet_style(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }
  [[nodiscard]] TableColumnStyle
  sheet_column_style(const ElementIdentifier element_id,
                     const std::uint32_t column) const override {
    const ElementRegistry::Sheet &sheet_element =
        m_registry->sheet_element_at(element_id);
    const pugi::xml_node column_node = sheet_element.column_node(column);

    TableColumnStyle result;
    if (const pugi::xml_attribute width = column_node.attribute("width")) {
      result.width = Measure(width.as_float(), DynamicUnit("ch"));
    }
    return result;
  }
  [[nodiscard]] TableRowStyle
  sheet_row_style(const ElementIdentifier element_id,
                  const std::uint32_t row) const override {
    const ElementRegistry::Sheet &sheet_element =
        m_registry->sheet_element_at(element_id);
    const pugi::xml_node row_node = sheet_element.row_node(row);

    TableRowStyle result;
    if (const pugi::xml_attribute height = row_node.attribute("ht")) {
      result.height = Measure(height.as_float(), DynamicUnit("pt"));
    }
    return result;
  }
  /// [ECMA-376] 18.3.1.4: a `c` without `s` shows its row's `s` where the
  /// row states `customFormat`, else its column's `style`.
  void sheet_set_cell_style(const ElementIdentifier element_id,
                            const std::uint32_t column, const std::uint32_t row,
                            const TableCellStyle &cell_style,
                            const TextStyle &text_style) override {
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(element_id);
    const ElementRegistry::Sheet::Cell *cell = sheet.cell(column, row);

    ElementIdentifier cell_id = null_element_id;
    if (cell == nullptr) {
      cell_id = insert_cell(element_id, column, row);
    } else {
      cell_id = cell->element_id;
      if (m_registry->sheet_cell_element_at(cell_id).is_covered) {
        throw UnsupportedOperation();
      }
    }

    pugi::xml_node node = get_node(cell_id);
    restyle_cell(
        node,
        shown_format(
            node, m_registry->sheet_element_at(element_id).column_node(column)),
        cell_style, text_style);
  }

  /// Applies row and cell styles; materializes missing cells where the new
  /// row style would hide a column style.
  void sheet_set_row_style(const ElementIdentifier element_id,
                           const std::uint32_t row,
                           const TableCellStyle &cell_style,
                           const TextStyle &text_style) override {
    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(element_id);
    const pugi::xml_node sheet_node = get_node(element_id);

    pugi::xml_node row_node = sheet.row_node(row);
    if (!row_node) {
      pugi::xml_node sheet_data = sheet_node.child("sheetData");
      if (!sheet_data) {
        throw UnsupportedOperation(); // 18.3.1.99 states one for every sheet
      }
      row_node = insert_row_node(sheet_data, row);
      row_node.append_attribute("r").set_value(row + 1);
      sheet.register_row(row, row_node);
    }
    const bool row_formatted = row_node.attribute("customFormat").as_bool();

    for (const pugi::xml_node cell : row_node.children("c")) {
      const TablePosition position(cell.attribute("r").value());
      restyle_cell(cell, shown_format(cell, sheet.column_node(position.column)),
                   cell_style, text_style);
    }
    if (!row_formatted) {
      for (const auto &[max, entry] : sheet.columns) {
        const std::uint32_t style = entry.node.attribute("style").as_uint();
        for (std::uint32_t column = entry.min;
             style != 0 && column <= max && column < sheet.dimensions.columns;
             ++column) {
          if (sheet.cell(column, row) == nullptr &&
              !is_covered_by_merge(sheet_node, {column, row})) {
            restyle_cell(get_node(insert_cell(element_id, column, row)), style,
                         cell_style, text_style);
          }
        }
      }
    }

    xml::set_attribute(
        row_node, "s",
        std::to_string(
            m_document->style_registry().create_cell_format(
                row_formatted ? row_node.attribute("s").as_uint() : 0,
                cell_style, text_style))
            .c_str());
    xml::set_attribute(row_node, "customFormat", "1");
  }

  /// Applies column and cell styles; materializes missing cells where a row
  /// style would hide the new column style.
  void sheet_set_column_style(const ElementIdentifier element_id,
                              const std::uint32_t column,
                              const TableCellStyle &cell_style,
                              const TextStyle &text_style) override {
    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(element_id);
    const pugi::xml_node sheet_node = get_node(element_id);
    const pugi::xml_node column_node = claim_column(sheet_node, sheet, column);

    for (const auto &[row, entry] : sheet.rows) {
      if (const ElementRegistry::Sheet::Cell *cell = sheet.cell(column, row);
          cell != nullptr) {
        restyle_cell(cell->node, shown_format(cell->node, column_node),
                     cell_style, text_style);
      } else if (entry.node.attribute("customFormat").as_bool() &&
                 !is_covered_by_merge(sheet_node, {column, row})) {
        restyle_cell(get_node(insert_cell(element_id, column, row)),
                     entry.node.attribute("s").as_uint(), cell_style,
                     text_style);
      }
    }

    xml::set_attribute(
        column_node, "style",
        std::to_string(m_document->style_registry().create_cell_format(
                           column_node.attribute("style").as_uint(), cell_style,
                           text_style))
            .c_str());
  }

  void sheet_insert_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    edit_sheet(element_id, {.index = row, .count = count});
  }
  void sheet_delete_rows(const ElementIdentifier element_id,
                         const std::uint32_t row,
                         const std::uint32_t count) override {
    edit_sheet(element_id, {.index = row, .count = count, .insert = false});
  }
  void sheet_insert_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    edit_sheet(
        element_id,
        {.axis = formula::Axis::column, .index = column, .count = count});
  }
  void sheet_delete_columns(const ElementIdentifier element_id,
                            const std::uint32_t column,
                            const std::uint32_t count) override {
    edit_sheet(element_id, {.axis = formula::Axis::column,
                            .index = column,
                            .count = count,
                            .insert = false});
  }

  /// The rows and the columns of the grid, `1048576` and `XFD`.
  static constexpr std::uint32_t row_limit = 1048576;
  static constexpr std::uint32_t column_limit = 16384;

  /// What a structural edit of one sheet rewrites beyond that sheet.
  struct Readers final {
    std::vector<ElementIdentifier> sheet_ids;
    std::vector<NamedWorksheet> worksheets;
    /// Every chart: one on any sheet may read the edited one.
    std::vector<pugi::xml_node> charts;
    /// The tables of every sheet but the edited one.
    std::vector<NamedWorksheet> other_tables;
  };

  /// The @ref Readers of an edit of @p element_id, read and checked to
  /// parse before anything is written.
  [[nodiscard]] Readers readers_of(const ElementIdentifier element_id) const {
    Readers result;
    try {
      for (ElementIdentifier id =
               element_first_child(m_document->root_element());
           id != null_element_id; id = element_next_sibling(id)) {
        const ElementRegistry::ElementRelations *sheet_relations =
            m_registry->element_relations(id);
        if (id != element_id) {
          for (const pugi::xml_node table :
               m_document->related_parts(sheet_relations->origin, "table")) {
            result.other_tables.push_back(
                {m_registry->sheet_element_at(id).name, table});
          }
        }
        const auto target = sheet_relations->relations->find(
            get_node(id).child("drawing").attribute("r:id").value());
        if (target == sheet_relations->relations->end()) {
          continue;
        }
        const AbsPath drawing_path =
            resolve_part_path(sheet_relations->origin, target->second);
        const pugi::xml_node drawing_root = m_document->part(drawing_path);
        const Relations &drawing_relations =
            m_document->relations_of(drawing_path);
        for (const pugi::xpath_node chart :
             drawing_root.select_nodes("//*[local-name()='chart']")) {
          if (const auto chart_target = drawing_relations.find(
                  chart.node().attribute("r:id").value());
              chart_target != drawing_relations.end()) {
            result.charts.push_back(m_document->part(
                resolve_part_path(drawing_path, chart_target->second)));
          }
        }
      }
    } catch (const std::exception &) {
      throw UnsupportedOperation();
    }

    for (ElementIdentifier id = element_first_child(m_document->root_element());
         id != null_element_id; id = element_next_sibling(id)) {
      result.sheet_ids.push_back(id);
      result.worksheets.push_back(
          {.name = m_registry->sheet_element_at(id).name,
           .node = get_node(id)});
    }
    check_formula_syntax(m_document->workbook());
    for (const NamedWorksheet &worksheet : result.worksheets) {
      check_formula_syntax(worksheet.node);
    }
    for (const pugi::xml_node chart : result.charts) {
      check_formula_syntax(chart);
    }
    for (const NamedWorksheet &table : result.other_tables) {
      check_formula_syntax(table.node);
    }
    return result;
  }

  /// Moves rows, cells and dependent references and parts (ECMA-376
  /// 18.3.1.73, 18.3.1.4).
  void edit_sheet(const ElementIdentifier element_id, formula::SheetEdit edit) {
    const bool rows_edited = edit.axis == formula::Axis::row;
    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(element_id);
    edit.sheet = sheet.name;
    pugi::xml_node sheet_node = get_node(element_id);

    // decided before anything is written
    for (const pugi::xml_node merge :
         sheet_node.child("mergeCells").children("mergeCell")) {
      if (breaks_merge(merge.attribute("ref").value(), edit,
                       rows_edited ? row_limit : column_limit)) {
        throw UnsupportedOperation();
      }
    }
    std::optional<std::uint32_t> last;
    for (const auto &[position, cell] : sheet.cells) {
      last = std::max(last.value_or(0),
                      rows_edited ? position.row : position.column);
      if (const pugi::xml_node formula = cell.node.child("f");
          std::string_view(formula.attribute("t").value()) == "array" &&
          cuts(formula.attribute("ref").value(), edit)) {
        throw UnsupportedOperation();
      }
    }
    // a `row` may state a format and no cell
    if (rows_edited && !sheet.rows.empty()) {
      last = std::max(last.value_or(0),
                      std::ranges::max(sheet.rows | std::views::keys));
    }
    if (edit.insert && last.has_value() && *last >= edit.index &&
        std::uint64_t{*last} + edit.count >=
            (rows_edited ? row_limit : column_limit)) {
      throw UnsupportedOperation();
    }

    // the parts the edit moves anything in, read before anything is written
    const ElementRegistry::ElementRelations &relations =
        *m_registry->element_relations(element_id);
    const auto related = [&](const pugi::xml_node reference) {
      const char *id = reference.attribute("r:id").value();
      const auto target = relations.relations->find(id);
      return target == relations.relations->end()
                 ? pugi::xml_node()
                 : m_document->part(
                       resolve_part_path(relations.origin, target->second));
    };
    pugi::xml_node drawing;
    pugi::xml_node notes;
    pugi::xml_node comments;
    pugi::xml_node threaded;
    std::vector<pugi::xml_node> tables;
    std::vector<pugi::xml_node> pivots;
    std::vector<pugi::xml_node> caches;
    try {
      pivots = m_document->related_parts(relations.origin, "pivotTable");
      caches = m_document->related_parts(AbsPath("/xl/workbook.xml"),
                                         "pivotCacheDefinition");
      drawing = related(sheet_node.child("drawing"));
      notes = related(sheet_node.child("legacyDrawing"));
      comments = m_document->related_part(relations.origin, "comments");
      threaded = m_document->related_part(relations.origin, "threadedComment");
      for (const pugi::xml_node part :
           sheet_node.child("tableParts").children("tablePart")) {
        if (const pugi::xml_node table = related(part)) {
          tables.push_back(table);
        }
      }
    } catch (const std::exception &) {
      throw UnsupportedOperation(); // a part that does not parse, as VML may
    }
    if (std::ranges::any_of(tables,
                            [&](const pugi::xml_node table) {
                              return cuts_table(table, edit);
                            }) ||
        std::ranges::any_of(pivots,
                            [&](const pugi::xml_node pivot) {
                              return cuts_pivot(pivot, edit);
                            }) ||
        std::ranges::any_of(caches, [&](const pugi::xml_node cache) {
          return loses_pivot_source(cache, edit);
        })) {
      throw UnsupportedOperation();
    }

    const auto [sheet_ids, worksheets, charts, other_tables] =
        readers_of(element_id);
    for (const pugi::xml_node table : tables) {
      check_formula_syntax(table);
    }
    move_workbook_references(
        m_document->workbook(), worksheets,
        m_document->related_part(AbsPath("/xl/workbook.xml"), "calcChain"),
        sheet_id_of(element_id), edit);
    m_document->drop_empty_calc_chain();

    for (const auto &[position, cell] : sheet.cells) {
      if (!move_position(position, edit).has_value()) {
        m_registry->invalidate(cell.element_id);
      }
    }
    pugi::xml_node sheet_data = sheet_node.child("sheetData");
    for (pugi::xml_node row_node = sheet_data.child("row"); row_node;) {
      const pugi::xml_node next = row_node.next_sibling("row");
      const std::uint32_t index = row_node.attribute("r").as_uint() - 1;
      if (rows_edited) {
        const auto moved = edit.span(index, index);
        if (!moved.has_value()) {
          sheet_data.remove_child(row_node);
          row_node = next;
          continue;
        }
        row_node.attribute("r").set_value(moved->first + 1);
      } else {
        // a hint of the columns the row holds, which the edit makes wrong
        row_node.remove_attribute("spans");
      }
      for (pugi::xml_node cell = row_node.child("c"); cell;) {
        const pugi::xml_node next_cell = cell.next_sibling("c");
        if (const std::optional<TablePosition> moved =
                move_position(TablePosition(cell.attribute("r").value()), edit);
            moved.has_value()) {
          cell.attribute("r").set_value(moved->to_string().c_str());
        } else {
          row_node.remove_child(cell);
        }
        cell = next_cell;
      }
      row_node = next;
    }
    if (!rows_edited) {
      move_columns(sheet_node, sheet, edit);
    }

    move_sheet_ranges(sheet_node, edit);
    move_breaks(sheet_node, edit);
    move_drawing(drawing, edit);
    move_comments(comments, threaded, notes, edit);
    for (const pugi::xml_node chart : charts) {
      move_chart(chart, edit);
    }
    for (const pugi::xml_node pivot : pivots) {
      move_pivot(pivot, edit);
    }
    for (const pugi::xml_node cache : caches) {
      move_pivot_cache(cache, edit);
    }
    for (const NamedWorksheet &table : other_tables) {
      move_table_formulas(table.node, table.name, edit);
    }
    std::vector<TableHeader> headers;
    for (const pugi::xml_node table : tables) {
      std::ranges::move(move_table(table, edit), std::back_inserter(headers));
    }

    if (pugi::xml_node merges = sheet_node.child("mergeCells")) {
      for (pugi::xml_node merge = merges.child("mergeCell"); merge;) {
        const pugi::xml_node next = merge.next_sibling("mergeCell");
        if (const std::optional<std::string> moved =
                move_addresses(merge.attribute("ref").value(), edit, sheet.name,
                               formula::Syntax::ooxml);
            moved.has_value()) {
          // Excel repairs a file that merges a single cell
          if (moved->empty() || is_single_cell(*moved)) {
            merges.remove_child(merge);
          } else {
            merge.attribute("ref").set_value(moved->c_str());
          }
        }
        merge = next;
      }
      if (!merges.child("mergeCell")) {
        sheet_node.remove_child(merges);
      } else if (pugi::xml_attribute merge_count = merges.attribute("count")) {
        merge_count.set_value(static_cast<std::uint32_t>(
            std::ranges::distance(merges.children("mergeCell"))));
      }
    }

    if (pugi::xml_attribute ref =
            sheet_node.child("dimension").attribute("ref");
        ref) {
      if (const std::optional<std::string> moved = move_addresses(
              ref.value(), edit, sheet.name, formula::Syntax::ooxml);
          moved.has_value()) {
        ref.set_value(moved->empty() ? "A1" : moved->c_str());
      }
    }
    std::uint32_t &extent =
        rows_edited ? sheet.dimensions.rows : sheet.dimensions.columns;
    if (edit.index < extent) {
      extent = edit.insert ? extent + edit.count
                           : extent - std::min(edit.count, extent - edit.index);
    }

    if (rows_edited) {
      decltype(sheet.rows) rows;
      for (const auto &[index, entry] : sheet.rows) {
        if (const auto moved = edit.span(index, index); moved.has_value()) {
          rows.emplace(moved->first, entry);
        }
      }
      sheet.rows = std::move(rows);
    }
    decltype(sheet.cells) cells;
    for (const auto &[position, cell] : sheet.cells) {
      if (const std::optional<TablePosition> at = move_position(position, edit);
          at.has_value()) {
        ElementRegistry::SheetCell &element =
            m_registry->sheet_cell_element_at(cell.element_id);
        element.position = *at;
        std::uint32_t &span =
            rows_edited ? element.span.rows : element.span.columns;
        const std::uint32_t first =
            rows_edited ? position.row : position.column;
        if (const auto moved = edit.span(first, first + span - 1);
            moved.has_value()) {
          span = moved->second - moved->first + 1;
        }
        cells.emplace(*at, cell);
      }
    }
    sheet.cells = std::move(cells);

    for (const ElementIdentifier id : sheet_ids) {
      index_shared_formulas(m_registry->sheet_element_at(id));
    }
    m_edits.note_moved();

    for (const TableHeader &header : headers) {
      sheet_set_cell(element_id, header.position.column, header.position.row,
                     CellValue(header.name));
    }
  }

  /// Moves, splits or shrinks `col` ranges and reindexes them (18.3.1.13).
  /// Inserted columns have no declaration; ranges cannot exceed `XFD`.
  static void move_columns(pugi::xml_node sheet_node,
                           ElementRegistry::Sheet &sheet,
                           const formula::SheetEdit &edit) {
    pugi::xml_node cols = sheet_node.child("cols");
    const auto place = [&](const pugi::xml_node col, const std::uint64_t first,
                           const std::uint64_t last) {
      if (first >= column_limit) {
        cols.remove_child(col);
        return;
      }
      xml::set_attribute(col, "min", std::to_string(first + 1).c_str());
      xml::set_attribute(
          col, "max",
          std::to_string(std::min<std::uint64_t>(last + 1, column_limit))
              .c_str());
    };
    for (pugi::xml_node col = cols.child("col"); col;) {
      const pugi::xml_node next = col.next_sibling("col");
      const std::uint32_t min = col.attribute("min").as_uint() - 1;
      const std::uint32_t max = col.attribute("max").as_uint() - 1;
      if (edit.insert && min < edit.index && edit.index <= max) {
        place(cols.insert_copy_after(col, col),
              std::uint64_t{edit.index} + edit.count,
              std::uint64_t{max} + edit.count);
        place(col, min, edit.index - 1);
      } else if (const auto span = edit.span(min, max); span.has_value()) {
        place(col, span->first, span->second);
      } else {
        cols.remove_child(col);
      }
      col = next;
    }
    if (cols && !cols.child("col")) {
      sheet_node.remove_child(cols);
    }
    register_columns(sheet, sheet_node.child("cols"));
  }

  static void register_columns(ElementRegistry::Sheet &sheet,
                               const pugi::xml_node cols) {
    sheet.columns.clear();
    for (const pugi::xml_node col : cols.children("col")) {
      sheet.register_column(col.attribute("min").as_uint() - 1,
                            col.attribute("max").as_uint() - 1, col);
    }
  }

  /// The masters of the shared groups, as the cells state them now.
  static void index_shared_formulas(ElementRegistry::Sheet &sheet) {
    sheet.shared_formulas.clear();
    for (const auto &[position, cell] : sheet.cells) {
      if (const pugi::xml_node formula = cell.node.child("f");
          std::string_view(formula.attribute("t").value()) == "shared" &&
          !std::string_view(formula.text().get()).empty()) {
        sheet.shared_formulas.emplace(formula.attribute("si").value(),
                                      ElementRegistry::Sheet::SharedFormula{
                                          position, formula.text().get()});
      }
    }
  }

  /// The number format the cell @p cell_id shows its value in.
  [[nodiscard]] const number_format::Format &
  number_format_of(const ElementIdentifier cell_id) const {
    const pugi::xml_node node = get_node(cell_id);
    const pugi::xml_node column_node =
        m_registry->sheet_element_at(element_parent(cell_id))
            .column_node(
                m_registry->sheet_cell_element_at(cell_id).position.column);
    return m_document->style_registry().number_format(
        shown_format(node, node.parent(), column_node).value_or(0));
  }

  /// What the cell shows for @p number: `TRUE` or `FALSE` for a boolean, the
  /// number formatted otherwise.
  [[nodiscard]] std::string shown_value(const ElementIdentifier cell_id,
                                        const pugi::xml_node cell,
                                        const double number) const {
    if (std::string_view(cell.attribute("t").value()) == "b") {
      return number != 0 ? "TRUE" : "FALSE";
    }
    return number_format_of(cell_id).format(number, m_document->epoch());
  }

  /// Resolves an unstated cell style through its row's `customFormat`, then
  /// its column, matching LibreOffice rather than the 18.3.1.4 default of 0.
  static std::optional<std::uint32_t>
  shown_format(const pugi::xml_node cell, const pugi::xml_node row_node,
               const pugi::xml_node column_node) {
    if (const pugi::xml_attribute style = cell.attribute("s")) {
      return style.as_uint();
    }
    if (row_node.attribute("customFormat").as_bool()) {
      return row_node.attribute("s").as_uint();
    }
    if (const pugi::xml_attribute style = column_node.attribute("style")) {
      return style.as_uint();
    }
    return std::nullopt;
  }

  static std::uint32_t shown_format(const pugi::xml_node cell,
                                    const pugi::xml_node column_node) {
    return shown_format(cell, cell.parent(), column_node).value_or(0);
  }

  /// Points the `s` of @p cell at @p base with the delta applied.
  void restyle_cell(pugi::xml_node cell, const std::uint32_t base,
                    const TableCellStyle &cell_style,
                    const TextStyle &text_style,
                    const std::optional<std::uint32_t> number_format_id = {}) {
    const std::uint32_t format =
        m_document->style_registry().create_cell_format(
            base, cell_style, text_style, number_format_id);
    pugi::xml_attribute attribute = cell.attribute("s");
    if (!attribute) {
      const pugi::xml_attribute reference = cell.attribute("r");
      attribute = reference ? cell.insert_attribute_after("s", reference)
                            : cell.prepend_attribute("s");
    }
    attribute.set_value(format);
  }

  /// Splits or creates a `col` for @p column and reindexes. New declarations
  /// need a width; Excel otherwise treats them as zero-width.
  static pugi::xml_node claim_column(const pugi::xml_node sheet_node,
                                     ElementRegistry::Sheet &sheet,
                                     const std::uint32_t column) {
    static constexpr std::array<std::string_view, 6> order{
        "sheetPr",       "dimension", "sheetViews",
        "sheetFormatPr", "cols",      "sheetData"};
    pugi::xml_node cols = sheet_node.child("cols");
    if (!cols) {
      cols = xml::insert_in_sequence(sheet_node, "cols", order);
    }

    pugi::xml_node node;
    if (const ElementRegistry::Sheet::Column *entry = sheet.column(column);
        entry != nullptr) {
      node = entry->node;
      const std::uint32_t min = node.attribute("min").as_uint();
      const std::uint32_t max = node.attribute("max").as_uint();
      if (column + 1 < max) {
        pugi::xml_node after = cols.insert_copy_after(node, node);
        xml::set_attribute(after, "min", std::to_string(column + 2).c_str());
      }
      if (column + 1 > min) {
        pugi::xml_node before = cols.insert_copy_before(node, node);
        xml::set_attribute(before, "max", std::to_string(column).c_str());
      }
    } else {
      // 18.3.1.17 states the `col`s in column order
      const pugi::xml_node next =
          cols.find_child([column](const pugi::xml_node col) {
            return col.attribute("min").as_uint() > column + 1;
          });
      node = next ? cols.insert_child_before("col", next)
                  : cols.append_child("col");
      const pugi::xml_node format = sheet_node.child("sheetFormatPr");
      const pugi::xml_attribute width = format.attribute("defaultColWidth");
      // Excel's own default for an 11pt Calibri
      xml::set_attribute(node, "width", width ? width.value() : "8.43");
    }
    xml::set_attribute(node, "min", std::to_string(column + 1).c_str());
    xml::set_attribute(node, "max", std::to_string(column + 1).c_str());

    register_columns(sheet, cols);
    return node;
  }

  [[nodiscard]] TableCellStyle
  sheet_cell_style(const ElementIdentifier element_id,
                   const std::uint32_t column,
                   const std::uint32_t row) const override {
    const ElementRegistry::Sheet &sheet_element =
        m_registry->sheet_element_at(element_id);
    const std::optional<std::uint32_t> format = shown_format(
        sheet_element.cell_node(column, row), sheet_element.row_node(row),
        sheet_element.column_node(column));
    if (!format.has_value()) {
      return {};
    }
    return m_document->style_registry().cell_style(*format).table_cell_style;
  }

  [[nodiscard]] std::optional<std::string>
  sheet_number_format(const ElementIdentifier element_id,
                      const std::uint32_t column,
                      const std::uint32_t row) const override {
    const ElementRegistry::Sheet &sheet_element =
        m_registry->sheet_element_at(element_id);
    return m_document->style_registry()
        .number_format(shown_format(sheet_element.cell_node(column, row),
                                    sheet_element.row_node(row),
                                    sheet_element.column_node(column))
                           .value_or(0))
        .code();
  }

  [[nodiscard]] TablePosition
  sheet_cell_position(const ElementIdentifier element_id) const override {
    return m_registry->sheet_cell_element_at(element_id).position;
  }
  [[nodiscard]] bool
  sheet_cell_is_covered(const ElementIdentifier element_id) const override {
    return m_registry->sheet_cell_element_at(element_id).is_covered;
  }
  [[nodiscard]] TableDimensions
  sheet_cell_span(const ElementIdentifier element_id) const override {
    return m_registry->sheet_cell_element_at(element_id).span;
  }
  [[nodiscard]] ValueType
  sheet_cell_value_type(const ElementIdentifier element_id) const override {
    // ECMA-376 `c/@t` defaults to "n" (number); strings come as shared ("s"),
    // inline ("inlineStr"), or formula ("str") cells.
    const pugi::xml_node node = get_node(element_id);
    const std::string type = node.attribute("t").value();
    if (type == "b") {
      return ValueType::boolean;
    }
    if (type == "e") {
      return ValueType::error;
    }
    if (type == "d") {
      return ValueType::date;
    }
    if (type == "s" || type == "str" || type == "inlineStr") {
      return ValueType::string;
    }
    if (node.child("v")) {
      switch (number_format_of(element_id).category()) {
      case number_format::Category::date:
        return ValueType::date;
      case number_format::Category::time:
        return ValueType::time;
      case number_format::Category::number:
        break;
      }
      return ValueType::float_number;
    }
    // a cell stating no value is empty, which one holding an empty text is not
    return ValueType::unknown;
  }
  /// ECMA-376 18.3.1.4 `c`: `v` is the value, `f` the formula, whose
  /// expression a shared group spells on its master only.
  [[nodiscard]] CellValue
  sheet_cell_value(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);

    CellValue result = CellValue(sheet_cell_value_type(element_id));
    if (result.type() == ValueType::float_number ||
        result.type() == ValueType::date || result.type() == ValueType::time ||
        result.type() == ValueType::boolean) {
      if (const std::optional<double> number =
              util::number::parse(node.child("v").text().get());
          number.has_value()) {
        // a date states days since 1899-12-30, whatever the workbook counts;
        // a time is a duration, which no epoch moves
        result = result
                     .with_number(result.type() == ValueType::date
                                      ? number_format::days_from_serial(
                                            *number, m_document->epoch())
                                      : *number)
                     .with_text(shown_value(element_id, node, *number));
      }
    }
    if (const pugi::xml_node formula = node.child("f")) {
      result = result.with_formula(formula_expression(element_id, formula));
    }
    return result;
  }

  [[nodiscard]] std::optional<TableDimensions>
  sheet_cell_array_span(const ElementIdentifier element_id) const override {
    return array_span_of(get_node(element_id).child("f"));
  }

  [[nodiscard]] std::optional<std::string>
  sheet_cell_number_format(const ElementIdentifier element_id) const override {
    return number_format_of(element_id).code();
  }

  /// [ECMA-376] 18.3.1.40: a member of a shared group states its `si` alone,
  /// and reads the master's expression moved by the offset between the two.
  [[nodiscard]] std::string
  formula_expression(const ElementIdentifier element_id,
                     const pugi::xml_node formula) const {
    std::string text = formula.text().get();
    if (!text.empty() ||
        std::string_view(formula.attribute("t").value()) != "shared") {
      return text;
    }
    const ElementIdentifier sheet_id =
        m_registry->element_at(element_id).parent_id;
    if (sheet_id == null_element_id) {
      return text;
    }
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(sheet_id);
    const auto master =
        sheet.shared_formulas.find(formula.attribute("si").value());
    if (master == sheet.shared_formulas.end()) {
      return text;
    }
    std::optional<formula::Node> node =
        formula::parse(master->second.expression, formula::Syntax::ooxml);
    if (!node.has_value()) {
      return master->second.expression;
    }
    const TablePosition position =
        m_registry->sheet_cell_element_at(element_id).position;
    formula::shift(*node,
                   static_cast<std::int64_t>(position.column) -
                       master->second.position.column,
                   static_cast<std::int64_t>(position.row) -
                       master->second.position.row);
    return formula::to_string(*node, formula::Syntax::ooxml);
  }

  [[nodiscard]] TextStyle
  line_break_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).paragraph_style;
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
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

    // the `v` of a number states its value, and the cell shows it formatted
    if (const pugi::xml_node cell = first.parent();
        std::string_view(first.name()) == "v" &&
        (std::string_view(cell.attribute("t").value()).empty() ||
         std::string_view(cell.attribute("t").value()) == "n" ||
         std::string_view(cell.attribute("t").value()) == "b")) {
      if (const std::optional<double> number =
              util::number::parse(first.text().get());
          number.has_value()) {
        return shown_value(element_parent(element_id), cell, *number);
      }
    }

    std::string result;
    for (pugi::xml_node node = first; node != last.next_sibling();
         node = node.next_sibling()) {
      result += get_text(node);
    }
    return result;
  }
  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  /// TODO a `<hyperlink>` is not modelled, so a link in a sheet has no href.
  [[nodiscard]] std::string link_href(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }

  [[nodiscard]] AnchorType frame_anchor_type(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return AnchorType::at_page;
  }
  [[nodiscard]] std::optional<TablePosition>
  frame_anchor_cell(const ElementIdentifier element_id) const override {
    const pugi::xml_node from = get_cell_anchor(element_id).child("xdr:from");
    if (!from) {
      return std::nullopt;
    }
    return TablePosition(from.child("xdr:col").text().as_uint(),
                         from.child("xdr:row").text().as_uint());
  }
  [[nodiscard]] std::optional<Measure>
  frame_x(const ElementIdentifier element_id) const override {
    if (const pugi::xml_node anchor = get_cell_anchor(element_id)) {
      return read_emus_text(anchor.child("xdr:from").child("xdr:colOff"));
    }
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:off").attribute("x"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_y(const ElementIdentifier element_id) const override {
    if (const pugi::xml_node anchor = get_cell_anchor(element_id)) {
      return read_emus_text(anchor.child("xdr:from").child("xdr:rowOff"));
    }
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:off").attribute("y"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_width(const ElementIdentifier element_id) const override {
    return frame_size(element_id, formula::Axis::column);
  }
  [[nodiscard]] std::optional<Measure>
  frame_height(const ElementIdentifier element_id) const override {
    return frame_size(element_id, formula::Axis::row);
  }
  [[nodiscard]] std::optional<std::int32_t> frame_z_index(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return std::nullopt;
  }
  [[nodiscard]] std::optional<DrawingTransform> frame_transform(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return std::nullopt;
  }
  [[nodiscard]] GraphicStyle
  frame_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node properties =
        get_freeform(element_id).child("xdr:spPr");
    if (!properties) {
      return {};
    }
    return read_rgb_freeform_style(properties);
  }
  [[nodiscard]] ShapeType
  frame_shape_type(const ElementIdentifier element_id) const override {
    return frame_path(element_id).has_value() ? ShapeType::custom
                                              : ShapeType::none;
  }
  [[nodiscard]] std::optional<DrawingPath>
  frame_path(const ElementIdentifier element_id) const override {
    return read_freeform_path(get_freeform(element_id).child("xdr:spPr"));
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
    if (const pugi::xml_attribute ref = node.attribute("r:embed"); ref) {
      if (const auto [relations, origin] = get_relations_and_origin(element_id);
          relations != nullptr) {
        if (const auto rel = relations->find(ref.value());
            rel != std::end(*relations)) {
          return resolve_part_path(origin, rel->second).string();
        }
      }
    }
    // an unresolvable relationship leaves no href rather than a broken one
    return "";
  }
  [[nodiscard]] std::optional<std::string>
  image_description(const ElementIdentifier element_id) const override {
    // the `a:blip` sits in `xdr:blipFill`, beside the picture's `xdr:nvPicPr`
    return read_image_description(get_node(element_id)
                                      .parent()
                                      .parent()
                                      .child("xdr:nvPicPr")
                                      .child("xdr:cNvPr"));
  }

private:
  Document *m_document{nullptr};
  SheetEdits m_edits;

  [[nodiscard]] pugi::xml_node
  get_node(const ElementIdentifier element_id) const {
    return m_registry->element_at(element_id).node;
  }

  /// The `xdr:sp` of the anchor @p element_id where it is a freeform with a
  /// colour. TODO its text, its theme colours and the preset shapes
  [[nodiscard]] pugi::xml_node
  get_freeform(const ElementIdentifier element_id) const {
    const pugi::xml_node shape = get_node(element_id).child("xdr:sp");
    return is_rgb_freeform(shape.child("xdr:spPr")) ? shape : pugi::xml_node();
  }

  /// The anchor @p element_id where it names a cell ([ECMA-376] 20.5.2.24 and
  /// 20.5.2.33) and holds something we draw. The `a:xfrm` may be missing.
  [[nodiscard]] pugi::xml_node
  get_cell_anchor(const ElementIdentifier element_id) const {
    const pugi::xml_node anchor = get_node(element_id);
    const bool drawn = anchor.child("xdr:pic") || get_freeform(element_id);
    return drawn && anchor.child("xdr:from") ? anchor : pugi::xml_node();
  }

  [[nodiscard]] std::optional<Measure>
  frame_size(const ElementIdentifier element_id,
             const formula::Axis axis) const {
    const char *name = axis == formula::Axis::column ? "cx" : "cy";
    const pugi::xml_node anchor = get_cell_anchor(element_id);
    if (const pugi::xml_node extent = anchor.child("xdr:ext")) {
      return read_emus_attribute(extent.attribute(name));
    }
    const pugi::xml_node stated = get_frame_xfrm(element_id).child("a:ext");
    // a level or an upright line states one of the two as 0
    const bool sized = stated.attribute("cx").as_llong() > 0 ||
                       stated.attribute("cy").as_llong() > 0;
    if (const pugi::xml_node to = anchor.child("xdr:to"); to && !sized) {
      const ElementIdentifier sheet = element_parent(element_id);
      const double size = corner_emus(sheet, to, axis) -
                          corner_emus(sheet, anchor.child("xdr:from"), axis);
      return Measure(std::max(0.0, size) / emus_per_point, DynamicUnit("pt"));
    }
    return read_emus_attribute(stated.attribute(name));
  }

  /// How far the anchor corner @p corner is from A1 at the sizes of Excel, for
  /// 11pt Calibri: 7px for a character, and 64px and 15pt for a column and a
  /// row where the sheet states no default. Hidden ones take no room.
  [[nodiscard]] double corner_emus(const ElementIdentifier sheet_id,
                                   const pugi::xml_node corner,
                                   const formula::Axis axis) const {
    constexpr double emus_per_character = 7 * 9525;
    const ElementRegistry::Sheet &sheet =
        m_registry->sheet_element_at(sheet_id);
    const pugi::xml_node format = get_node(sheet_id).child("sheetFormatPr");
    const auto size = [](const pugi::xml_node node, const char *name,
                         const double usual) {
      return node.attribute("hidden").as_bool()
                 ? 0
                 : node.attribute(name).as_double(usual);
    };

    if (axis == formula::Axis::row) {
      const std::uint32_t end =
          std::min(corner.child("xdr:row").text().as_uint(), row_limit);
      const double usual = format.attribute("defaultRowHeight").as_double(15);
      double points = usual * end;
      for (const auto &[row, entry] : sheet.rows) {
        if (row < end) {
          points += size(entry.node, "ht", usual) - usual;
        }
      }
      return points * emus_per_point +
             corner.child("xdr:rowOff").text().as_double();
    }

    const std::uint32_t end =
        std::min(corner.child("xdr:col").text().as_uint(), column_limit);
    const double usual =
        format.attribute("defaultColWidth").as_double(64.0 / 7);
    double characters = usual * end;
    for (const auto &[last, entry] : sheet.columns) {
      if (entry.min < end) {
        characters += (size(entry.node, "width", usual) - usual) *
                      (std::min(last + 1, end) - entry.min);
      }
    }
    return characters * emus_per_character +
           corner.child("xdr:colOff").text().as_double();
  }

  /// The `a:xfrm` of what the anchor @p element_id holds.
  [[nodiscard]] pugi::xml_node
  get_frame_xfrm(const ElementIdentifier element_id) const {
    const pugi::xml_node picture = get_node(element_id).child("xdr:pic");
    return (picture ? picture : get_freeform(element_id))
        .child("xdr:spPr")
        .child("a:xfrm");
  }

  /// A new `row` in @p sheet_data, before the first one past @p row: 18.3.1.80
  /// states them in row order.
  static pugi::xml_node insert_row_node(pugi::xml_node sheet_data,
                                        const std::uint32_t row) {
    for (const pugi::xml_node child : sheet_data.children("row")) {
      if (child.attribute("r").as_uint() > row + 1) {
        return sheet_data.insert_child_before("row", child);
      }
    }
    return sheet_data.append_child("row");
  }

  /// A new `c` in @p row_node, before the first one past @p column: 18.3.1.73
  /// states them in column order.
  static pugi::xml_node insert_cell_node(pugi::xml_node row_node,
                                         const std::uint32_t column) {
    for (const pugi::xml_node child : row_node.children("c")) {
      if (TablePosition(child.attribute("r").value()).column > column) {
        return row_node.insert_child_before("c", child);
      }
    }
    return row_node.append_child("c");
  }

  /// Widens the sheet's extent and its `dimension` (18.3.1.35) to hold
  /// @p position.
  static void grow_dimension(const pugi::xml_node sheet_node,
                             ElementRegistry::Sheet &sheet,
                             const TablePosition &position) {
    if (position.column < sheet.dimensions.columns &&
        position.row < sheet.dimensions.rows) {
      return;
    }
    sheet.dimensions.columns =
        std::max(sheet.dimensions.columns, position.column + 1);
    sheet.dimensions.rows = std::max(sheet.dimensions.rows, position.row + 1);

    pugi::xml_attribute ref = sheet_node.child("dimension").attribute("ref");
    if (!ref) {
      return; // it is optional, and a reader without it takes the cells
    }
    const std::string value = ref.value();
    const TablePosition stated =
        !value.contains(':') ? TablePosition(value) : TableRange(value).from();
    const TableRange grown(
        TablePosition(std::min(stated.column, position.column),
                      std::min(stated.row, position.row)),
        TablePosition(sheet.dimensions.columns - 1, sheet.dimensions.rows - 1));
    ref.set_value(grown.to_string().c_str());
  }

  /// Whether a merge covers @p position without anchoring it - Excel ignores
  /// what a covered `c` holds.
  static bool is_covered_by_merge(const pugi::xml_node sheet_node,
                                  const TablePosition &position) {
    for (const pugi::xml_node merge_node :
         sheet_node.child("mergeCells").children("mergeCell")) {
      const std::string ref = merge_node.attribute("ref").value();
      if (!ref.contains(':')) {
        continue;
      }
      const TableRange range(ref);
      if (range.contains(position) && !(position == range.from())) {
        return true;
      }
    }
    return false;
  }

  /// The `c` of (@p column, @p row), and the `row` around it, stated where the
  /// file states neither.
  [[nodiscard]] ElementIdentifier insert_cell(const ElementIdentifier sheet_id,
                                              const std::uint32_t column,
                                              const std::uint32_t row) {
    const pugi::xml_node sheet_node = get_node(sheet_id);
    const TablePosition position(column, row);
    if (is_covered_by_merge(sheet_node, position)) {
      throw UnsupportedOperation();
    }

    ElementRegistry::Sheet &sheet = m_registry->sheet_element_at(sheet_id);

    pugi::xml_node row_node;
    if (const ElementRegistry::Sheet::Row *row_entry = sheet.row(row);
        row_entry != nullptr) {
      row_node = row_entry->node;
    } else {
      pugi::xml_node sheet_data = sheet_node.child("sheetData");
      if (!sheet_data) {
        throw UnsupportedOperation(); // 18.3.1.99 states one for every sheet
      }
      row_node = insert_row_node(sheet_data, row);
      row_node.append_attribute("r").set_value(row + 1);
      sheet.register_row(row, row_node);
    }

    pugi::xml_node cell_node = insert_cell_node(row_node, column);
    cell_node.append_attribute("r").set_value(position.to_string().c_str());

    const auto &[cell_id, unused1, unused2] =
        m_registry->create_sheet_cell_element(cell_node, position);
    m_registry->append_sheet_cell(sheet_id, cell_id);
    sheet.register_cell(column, row, cell_node, cell_id);

    grow_dimension(sheet_node, sheet, position);

    return cell_id;
  }

  [[nodiscard]] std::pair<const Relations *, AbsPath>
  get_relations_and_origin(const ElementIdentifier element_id) const {
    if (element_id == null_element_id) {
      return {nullptr, {}};
    }
    if (const ElementRegistry::ElementRelations *element_relations =
            m_registry->element_relations(element_id);
        element_relations != nullptr) {
      return {element_relations->relations, element_relations->origin};
    }
    const ElementIdentifier parent_id = element_parent(element_id);
    return get_relations_and_origin(parent_id);
  }

  [[nodiscard]] static std::string get_text(const pugi::xml_node node) {
    if (const std::string name = node.name(); name == "t" || name == "v") {
      return node.text().get();
    }

    return "";
  }

  [[nodiscard]] ResolvedStyle
  get_partial_style(const ElementIdentifier element_id) const {
    if (const ElementType type = element_type(element_id);
        type == ElementType::sheet_cell) {
      return get_partial_cell_style(element_id);
    }
    return {};
  }

  [[nodiscard]] ResolvedStyle
  get_partial_cell_style(const ElementIdentifier element_id) const {
    const pugi::xml_node node = get_node(element_id);
    const pugi::xml_node column_node =
        m_registry->sheet_element_at(element_parent(element_id))
            .column_node(
                m_registry->sheet_cell_element_at(element_id).position.column);
    if (const std::optional<std::uint32_t> format =
            shown_format(node, node.parent(), column_node);
        format.has_value()) {
      return m_document->style_registry().cell_style(*format);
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
    base.override(get_partial_style(element_id));
    return base;
  }
};

EngineAdapters create_adapters(Document &document, ElementRegistry &registry) {
  auto adapter = std::make_unique<ElementAdapter>(document, registry);
  ElementAdapter *raw = adapter.get();
  return {.element = std::move(adapter),
          .spreadsheet_view = raw,
          .element_editor = raw,
          .spreadsheet_editor = raw};
}

} // namespace

} // namespace odr::internal::ooxml::spreadsheet
