#pragma once

#include <odr/internal/common/document.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_element_registry.hpp>
#include <odr/internal/ooxml/spreadsheet/ooxml_spreadsheet_style.hpp>

#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::ooxml::spreadsheet {

class Document final : public internal::Document {
public:
  Document(std::shared_ptr<abstract::ReadableFilesystem> files,
           EncryptionState encryption_state,
           std::shared_ptr<zip::util::Archive> archive = nullptr);

  [[nodiscard]] const ElementRegistry &element_registry() const;
  [[nodiscard]] const StyleRegistry &style_registry() const;
  StyleRegistry &style_registry();

  /// Where a date serial counts from, as `workbookPr/@date1904` says.
  [[nodiscard]] number_format::Epoch epoch() const;
  /// Excel's settings, and the epoch of the workbook.
  [[nodiscard]] formula::Settings formula_settings() const;
  /// The `definedName` entries of the workbook.
  [[nodiscard]] std::vector<formula::Name> formula_names() const;
  [[nodiscard]] std::vector<formula::ExternalSheet>
  formula_external_sheets() const;

  /// The `workbook` element of `xl/workbook.xml`.
  [[nodiscard]] pugi::xml_node workbook() const;
  /// The root element of the part at @p path, read on first use and written
  /// back by `save`. Null where the package has none.
  /// @throws std::exception where the part does not parse.
  [[nodiscard]] pugi::xml_node part(const AbsPath &path);
  /// The relationships of the part at @p path, which @ref part read.
  [[nodiscard]] const Relations &relations_of(const AbsPath &path) const;
  /// @ref part for the one a relationship of @p type leads to from @p origin.
  [[nodiscard]] pugi::xml_node related_part(const AbsPath &origin,
                                            std::string_view type);
  /// @ref part for every one a relationship of @p type leads to.
  [[nodiscard]] std::vector<pugi::xml_node>
  related_parts(const AbsPath &origin, std::string_view type);

  /// Drops the calc chain where an edit took its last cell, with its
  /// relationship and its content type: ECMA-376 18.6.1 `calcChain` holds
  /// one `c` at least.
  void drop_empty_calc_chain();

  /// An empty worksheet named @p name at @p index among the sheets, with its
  /// part, relationship, content type and `sheet` entry.
  ElementIdentifier insert_sheet(std::uint32_t index, const std::string &name);
  /// Takes the sheet @p sheet, the @p index -th, named @p name, out of the
  /// workbook: its `sheet` entry, relationship, content type, part and the
  /// names local to it go aside for @ref restore_sheet. References to it stay
  /// as written; `save` writes them as `#REF!` while it is gone.
  void remove_sheet(ElementIdentifier sheet, std::uint32_t index,
                    const std::string &name);
  /// Puts back what @ref remove_sheet took of @p sheet, where it was.
  /// @throws std::invalid_argument for a sheet it did not take.
  void restore_sheet(ElementIdentifier sheet);
  /// Puts the sheet @p sheet at @p index among the sheets, counted after the
  /// move, with what counts sheets by position.
  void move_sheet(ElementIdentifier sheet, std::uint32_t index);

  /// A freeform drawing @p stroke in an `xdr:absoluteAnchor` of the sheet
  /// @p sheet, whose drawing part is made where it has none.
  ElementIdentifier insert_stroke(ElementIdentifier sheet,
                                  const abstract::NewStroke &stroke);

  [[nodiscard]] bool is_editable() const noexcept override;
  [[nodiscard]] bool is_savable(bool encrypted) const noexcept override;

  void save(std::ostream &out) const override;
  void save(std::ostream &out, const char *password) const override;

private:
  void write_package_(std::ostream &out) const;

  XmlDocumentsAndRelations m_xml_documents_and_relations;
  SharedStrings m_shared_strings;
  /// The parts `save` writes back from their dom; the rest is byte-copied.
  std::vector<AbsPath> m_written_parts;
  /// The parts of the package `save` leaves out.
  std::vector<AbsPath> m_dropped_parts;

  /// What @ref remove_sheet took aside, in the order it took it.
  struct RemovedSheet final {
    ElementIdentifier sheet{null_element_id};
    std::string name;
    /// The workbook's `sheetId`, which a calculation chain names it by.
    std::string sheet_id;
    std::string relationship_id;
    std::string target;
    /// Where it sat among the sheets, for what counts sheets by position.
    std::uint32_t index{0};
    AbsPath path;
    /// Which of its part and its relationships `save` writes from their dom.
    std::vector<AbsPath> written;
    /// Holds its `sheet` entry and its local names, in the workbook's
    /// parking.
    pugi::xml_node parked;
    pugi::xml_node relationship;
    pugi::xml_node content_type;
  };
  std::vector<RemovedSheet> m_removed_sheets;

  ElementRegistry m_element_registry;
  StyleRegistry m_style_registry;
  number_format::Epoch m_epoch{number_format::Epoch::from_1900};

  pugi::xml_node create_styles_();
  /// @ref part, made with a root @p name in @p xmlns where the package has
  /// none.
  pugi::xml_node ensure_part_(const AbsPath &path, const char *name,
                              const char *xmlns);
  /// The path of the drawing part of @p sheet, made where it has none.
  AbsPath ensure_drawing_(ElementIdentifier sheet);

  std::pair<pugi::xml_document &, Relations &> parse_xml_(const AbsPath &path);
  /// Moves what counts sheets by position after the sheet at @p from went to
  /// @p to; no @p from is an insert, no @p to a removal.
  void renumber_sheets_(std::optional<std::uint32_t> from,
                        std::optional<std::uint32_t> to);
  /// Copies of the parts that read a removed sheet, with every reference to
  /// it written as `#REF!`, by path; empty while none is removed.
  [[nodiscard]] std::unordered_map<AbsPath, pugi::xml_document>
  without_removed_sheets_() const;
};

} // namespace odr::internal::ooxml::spreadsheet
