#include <odr/internal/common/sheet_cell_source.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

namespace odr::internal {

namespace {

/// Converts a cached value; null for a missing formula result or unrecognized
/// error.
std::optional<formula::Value> value_of(const CellValue &value,
                                       const formula::Settings &settings) {
  using formula::Value;
  // Old LibreOffice and OpenOffice store errors as numeric zero with
  // localized error text or an `Err:` code.
  if (value.has_formula() && value.type() == ValueType::float_number &&
      value.has_text()) {
    if (const std::optional<formula::ErrorType> error =
            formula::error_of_text(value.text());
        error.has_value()) {
      return Value{*error};
    }
    if (value.text().starts_with('#') || value.text().starts_with("Err:")) {
      return std::nullopt;
    }
  }
  switch (value.type()) {
  case ValueType::unknown:
    if (value.has_formula()) {
      return std::nullopt;
    }
    return Value{formula::Empty{}};
  case ValueType::string:
    return Value{value.has_text() ? value.text() : std::string()};
  case ValueType::float_number:
  case ValueType::time:
    if (!value.has_number()) {
      return std::nullopt;
    }
    return Value{value.number()};
  case ValueType::date:
    if (!value.has_number()) {
      return std::nullopt;
    }
    return Value{settings.serial(value.number())};
  case ValueType::boolean:
    if (!value.has_number()) {
      return std::nullopt;
    }
    return Value{value.number() != 0};
  case ValueType::error:
    // as LibreOffice reads an xlsx `t="e"` without a `v`
    if (!value.has_formula() && (!value.has_text() || value.text().empty())) {
      return Value{formula::Empty{}};
    }
    if (const std::optional<formula::ErrorType> error =
            value.has_text() ? formula::error_of_text(value.text())
                             : std::nullopt;
        error.has_value()) {
      return Value{*error};
    }
    return std::nullopt;
  }
  return std::nullopt;
}

/// Rejects a neighboring cell returned for a covered ODS position, which
/// reads as empty.
bool is_at(const SheetCell &cell, const TablePosition &position) {
  return !cell || cell.position() == position;
}

const abstract::SpreadsheetView &
spreadsheet_of(const abstract::Document &document) {
  const abstract::SpreadsheetView *spreadsheet = document.spreadsheet_view();
  if (spreadsheet == nullptr) {
    throw UnsupportedOperation();
  }
  return *spreadsheet;
}

} // namespace

SheetCellSource::SheetCellSource(const abstract::Document &document)
    : m_view{document.element_view()},
      m_syntax{formula::syntax_of(document.file_type())} {
  const abstract::SpreadsheetView &spreadsheet = spreadsheet_of(document);
  m_settings = spreadsheet.spreadsheet_formula_settings();
  for (formula::Name &name : spreadsheet.spreadsheet_formula_names()) {
    m_names[util::string::to_lower(name.name)].push_back(std::move(name));
  }
  m_external = spreadsheet.spreadsheet_external_sheets();
  for (formula::ExternalSheet &copy : m_external) {
    auto &cells = m_external_cells.emplace_back();
    TableDimensions &extent = m_external_extents.emplace_back();
    for (auto &[position, value] : copy.cells) {
      cells.emplace(std::uint64_t{position.row} << 32 | position.column,
                    std::move(value));
      extent.rows = std::max(extent.rows, position.row + 1);
      extent.columns = std::max(extent.columns, position.column + 1);
    }
    copy.cells.clear();
  }
  if (m_view == nullptr) {
    return;
  }
  for (Element child = Element(m_view, document.root_element()).first_child();
       child; child = child.next_sibling()) {
    if (child.type() != ElementType::sheet) {
      continue;
    }
    const Sheet sheet = child.as_sheet();
    // a formula names a sheet without case, as the applications writing one do
    m_by_name.emplace(util::string::to_lower(sheet.name()),
                      static_cast<std::uint32_t>(m_sheets.size()));
    m_sheets.push_back(sheet);
  }
}

std::optional<std::uint32_t>
SheetCellSource::sheet(const std::string_view name) const noexcept {
  const auto found = m_by_name.find(util::string::to_lower(name));
  if (found == m_by_name.end()) {
    return std::nullopt;
  }
  return found->second;
}

bool SheetCellSource::is_missing_sheet(
    const std::string_view name) const noexcept {
  return !sheet(name).has_value();
}

std::optional<std::uint32_t>
SheetCellSource::external_sheet(const std::string_view document,
                                const std::string_view sheet) const noexcept {
  std::string copy = "'";
  copy += document;
  copy += "'#";
  copy += sheet;
  if (const auto found = m_by_name.find(util::string::to_lower(copy));
      found != m_by_name.end()) {
    return found->second;
  }
  for (std::size_t i = 0; i < m_external.size(); ++i) {
    if (m_external[i].document == document &&
        util::string::equals_ignore_case(m_external[i].sheet, sheet)) {
      return static_cast<std::uint32_t>(m_sheets.size() + i);
    }
  }
  return std::nullopt;
}

std::optional<formula::Value>
SheetCellSource::cell(const SheetPosition &position) const noexcept {
  if (position.sheet >= m_sheets.size()) {
    const std::size_t copy = position.sheet - m_sheets.size();
    if (copy >= m_external_cells.size()) {
      return std::nullopt;
    }
    const auto found = m_external_cells[copy].find(
        std::uint64_t{position.cell.row} << 32 | position.cell.column);
    return found != m_external_cells[copy].end() ? found->second
                                                 : formula::Value{};
  }
  if (const auto known = m_cells.find(position); known != m_cells.end()) {
    return known->second;
  }
  if (m_unreadable.contains(position.sheet)) {
    return std::nullopt;
  }
  std::optional<formula::Value> value;
  try {
    const SheetCell cell =
        m_sheets[position.sheet].cell(position.cell.column, position.cell.row);
    value = is_at(cell, position.cell) ? value_of(cell.value(), m_settings)
                                       : formula::Value{formula::Empty{}};
  } catch (...) {
    // a cell of a broken file has no answer
    return std::nullopt;
  }
  m_cells.emplace(position, value);
  return value;
}

TableDimensions
SheetCellSource::extent(const std::uint32_t sheet) const noexcept {
  if (sheet >= m_sheets.size()) {
    const std::size_t copy = sheet - m_sheets.size();
    return copy < m_external_extents.size() ? m_external_extents[copy]
                                            : TableDimensions();
  }
  if (const auto known = m_extents.find(sheet); known != m_extents.end()) {
    return known->second;
  }
  // a sheet of a broken file reaches as far as a reference does, so that a
  // read of it asks `cell`, which has no answer, and is not read as empty
  constexpr std::uint32_t unbounded = std::numeric_limits<std::uint32_t>::max();
  if (m_unreadable.contains(sheet)) {
    return TableDimensions(unbounded, unbounded);
  }
  // the stated cells, a formula without a result too, which shows no content
  TableDimensions extent;
  try {
    if (const std::optional<std::vector<RowBand>> &sheet_bands = bands(sheet);
        sheet_bands.has_value()) {
      for (const RowBand &band : *sheet_bands) {
        extent.rows = std::max(extent.rows, band.end_row);
        for (const CellRun &run : band.cells) {
          extent.columns = std::max(extent.columns, run.end_column);
        }
      }
    } else {
      extent = m_sheets[sheet].content(std::nullopt);
    }
  } catch (...) {
    m_unreadable.insert(sheet);
    return TableDimensions(unbounded, unbounded);
  }
  m_extents.emplace(sheet, extent);
  return extent;
}

std::optional<formula::Node>
SheetCellSource::name(const std::string_view name,
                      const std::uint32_t sheet) const noexcept {
  const auto found = m_names.find(util::string::to_lower(name));
  if (found == m_names.end() || !m_syntax.has_value()) {
    return std::nullopt;
  }
  const formula::Name *named = formula::find_name(found->second, name, sheet);
  if (named == nullptr) {
    return std::nullopt;
  }
  try {
    return formula::parse(named->expression, *m_syntax);
  } catch (...) {
    return std::nullopt;
  }
}

const std::optional<std::vector<SheetCellSource::RowBand>> &
SheetCellSource::bands(const std::uint32_t sheet) const {
  if (const auto known = m_bands.find(sheet); known != m_bands.end()) {
    return known->second;
  }
  std::optional<std::vector<RowBand>> result;
  const ElementIdentifier sheet_id = m_sheets[sheet].identifier();
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<CellRun>>
      by_rows;
  if (m_view->sheet_view(sheet_id)->sheet_visit_cells(
          sheet_id, [&](const std::uint32_t column, const std::uint32_t row,
                        const TableDimensions &repeated,
                        const ElementIdentifier cell_id) {
            by_rows[{row, row + repeated.rows}].push_back(CellRun{
                column, column + repeated.columns,
                value_of(Element(m_view, cell_id).as_sheet_cell().value(),
                         m_settings)});
          })) {
    result.emplace();
    for (auto &[rows, cells] : by_rows) {
      std::ranges::sort(cells, {}, &CellRun::first_column);
      result->push_back(RowBand{rows.first, rows.second, std::move(cells)});
    }
  }
  return m_bands.emplace(sheet, std::move(result)).first->second;
}

formula::Result<void> SheetCellSource::for_each_cell(
    const formula::Area &area,
    const std::function<formula::Result<void>(
        const SheetPosition &, const std::optional<formula::Value> &)> &visit)
    const noexcept {
  if (area.sheet >= m_sheets.size()) {
    // the copy of another document's sheet
    return CellSource::for_each_cell(area, visit);
  }
  if (m_unreadable.contains(area.sheet)) {
    return formula::no_answer();
  }
  try {
    const std::optional<std::vector<RowBand>> &sheet_bands = bands(area.sheet);
    if (!sheet_bands.has_value()) {
      return CellSource::for_each_cell(area, visit);
    }
    const TablePosition &from = area.range.from();
    const TablePosition &to = area.range.to();
    for (const RowBand &band : *sheet_bands) {
      if (band.end_row <= from.row || band.first_row > to.row) {
        continue;
      }
      for (std::uint32_t row = std::max(band.first_row, from.row);
           row < band.end_row && row <= to.row; ++row) {
        for (const CellRun &run : band.cells) {
          for (std::uint32_t column = std::max(run.first_column, from.column);
               column < run.end_column && column <= to.column; ++column) {
            if (formula::Result<void> visited =
                    visit(SheetPosition(area.sheet, column, row), run.value);
                !visited.has_value()) {
              return visited;
            }
          }
        }
      }
    }
    return {};
  } catch (...) {
    // the view could not visit the cells of a broken file
    m_unreadable.insert(area.sheet);
    return formula::no_answer();
  }
}

const formula::Settings &SheetCellSource::settings() const noexcept {
  return m_settings;
}

const std::vector<Sheet> &SheetCellSource::sheets() const noexcept {
  return m_sheets;
}

} // namespace odr::internal
