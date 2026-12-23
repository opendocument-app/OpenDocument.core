#include <odr/internal/common/sheet_recalculation.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/common/sheet_cell_source.hpp>
#include <odr/internal/common/sheet_dependencies.hpp>
#include <odr/internal/common/sheet_edits.hpp>
#include <odr/internal/formula/formula_dependencies.hpp>
#include <odr/internal/formula/formula_evaluator.hpp>
#include <odr/internal/formula/formula_function.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/formula/formula_recalculator.hpp>

#include <odr/internal/number_format/number_format.hpp>

#include <algorithm>
#include <ctime>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace odr::internal {

namespace {

/// The most positions of spanned formula cells a recalculation reads.
constexpr std::size_t span_limit = 1 << 20;

/// Days since 1899-12-30 of this moment in the local time of the machine, as
/// a spreadsheet application computes `NOW()`.
double local_now() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  return static_cast<double>(number_format::days_from_civil(
             local.tm_year + 1900, static_cast<std::uint32_t>(local.tm_mon + 1),
             static_cast<std::uint32_t>(local.tm_mday))) +
         (local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec) / 86400.0;
}

/// The settings of the document, with the clock and the random numbers a
/// recalculation computes `NOW` and `RAND` with.
formula::Settings recalculating(formula::Settings settings) {
  settings.now = local_now();
  settings.random =
      [generator = std::make_shared<std::mt19937_64>(std::random_device{}())] {
        return std::uniform_real_distribution<double>(0, 1)(*generator);
      };
  return settings;
}

/// @p value as a cell states it. A number is the serial the formula computes
/// with, which the writer shows by the cell's format.
CellValue cell_value_of(const formula::Value &value) {
  if (const auto *number = std::get_if<double>(&value.content)) {
    return CellValue(ValueType::float_number).with_number(*number);
  }
  if (const auto *text = std::get_if<std::string>(&value.content)) {
    return CellValue(*text);
  }
  if (const auto *boolean = std::get_if<bool>(&value.content)) {
    return CellValue(ValueType::boolean).with_number(*boolean ? 1 : 0);
  }
  if (const auto *error = std::get_if<formula::ErrorType>(&value.content)) {
    return CellValue(ValueType::error)
        .with_text(std::string(formula::to_string(*error)));
  }
  return CellValue(ValueType::float_number).with_number(0);
}

} // namespace

} // namespace odr::internal

namespace odr {

void internal::recalculate_edits(abstract::Document &document) {
  abstract::SpreadsheetEditor *spreadsheet = document.spreadsheet_editor();
  if (spreadsheet == nullptr) {
    return;
  }
  SheetEdits &edits = spreadsheet->spreadsheet_edits();
  const std::lock_guard lock(edits.mutex());
  if (!edits.moved() && edits.written().empty()) {
    return;
  }
  try {
    std::ignore = recalculate(document);
  } catch (const UnsupportedOperation &) {
    return;
  }
}

internal::SheetRecalculation
internal::recalculate(abstract::Document &document) {
  SheetRecalculation result;
  const std::optional<formula::Syntax> syntax =
      formula::syntax_of(document.file_type());
  const abstract::ElementView *view = document.element_view();
  abstract::ElementEditor *editor = document.element_editor();
  abstract::SpreadsheetEditor *spreadsheet = document.spreadsheet_editor();
  if (!syntax.has_value() || view == nullptr || editor == nullptr ||
      spreadsheet == nullptr) {
    return result;
  }
  const SheetCellSource source(document);

  std::unordered_map<ElementIdentifier, std::uint32_t> sheet_index;
  std::unordered_map<SheetPosition, formula::FormulaCell> formulas;
  // the formulas that stand for more than their own cell: a repeat, which
  // the evaluator does not compute apart, and an array formula's range
  std::vector<formula::FormulaSpan> spans;
  std::size_t spanned_positions = 0;
  for (std::uint32_t index = 0; index < source.sheets().size(); ++index) {
    const ElementIdentifier sheet_id = source.sheets()[index].identifier();
    sheet_index.emplace(sheet_id, index);
    view->sheet_view(sheet_id)->sheet_visit_formulas(
        sheet_id, [&](const std::uint32_t column, const std::uint32_t row,
                      const TableDimensions &span, const bool array,
                      const std::string &text) {
          constexpr auto max = std::numeric_limits<std::uint32_t>::max();
          if (span.rows > max - row || span.columns > max - column) {
            throw UnsupportedOperation();
          }
          const SheetPosition position(index, column, row);
          const bool spanned = array || span.rows > 1 || span.columns > 1;
          formulas[position] =
              formula::FormulaCell{formula::parse(text, *syntax), spanned};
          if (spanned) {
            const std::uint64_t count = std::uint64_t{span.rows} * span.columns;
            if (count > span_limit - spanned_positions) {
              throw UnsupportedOperation();
            }
            spanned_positions += static_cast<std::size_t>(count);
            spans.push_back(formula::FormulaSpan{position, span, array});
          }
        });
  }
  for (const formula::FormulaSpan &span : spans) {
    std::optional<formula::Node> node = std::move(formulas.at(span.first).node);
    for_each_position(span, [&](const SheetPosition &position) {
      formulas[position] =
          span.array
              ? formula::FormulaCell{position == span.first ? node
                                                            : std::nullopt,
                                     false, position != span.first, span}
              : formula::FormulaCell{std::nullopt, true, false, std::nullopt};
    });
  }

  SheetEdits &edits = spreadsheet->spreadsheet_edits();
  const SheetDependencies &graph = edits.dependencies();
  std::vector<SheetPosition> stale;
  if (edits.moved()) {
    for (const auto &[position, formula] : formulas) {
      stale.push_back(position);
    }
  } else {
    std::vector<SheetPosition> written;
    for (const auto &[sheet_id, position] : edits.written()) {
      if (const auto index = sheet_index.find(sheet_id);
          index != sheet_index.end()) {
        written.emplace_back(index->second, position);
      }
    }
    stale = graph.dependents(written);
    for (const auto &[position, formula] : formulas) {
      if (!source.cell(position).has_value() ||
          (formula.node.has_value() && formula::is_volatile(*formula.node))) {
        stale.push_back(position);
      }
    }
    stale.insert(stale.end(), graph.unresolved().begin(),
                 graph.unresolved().end());
  }
  std::unordered_set<SheetPosition> stale_set(stale.begin(), stale.end());
  // what reads a stale cell is stale, and a span is stale where one position
  // of it is, until neither adds a cell
  for (std::size_t size = 0; size != stale_set.size();) {
    size = stale_set.size();
    const std::vector<SheetPosition> reached = graph.dependents(
        std::vector<SheetPosition>(stale_set.begin(), stale_set.end()));
    stale_set.insert(reached.begin(), reached.end());
    for (const formula::FormulaSpan &span : spans) {
      bool any = false;
      for_each_position(span, [&](const SheetPosition &position) {
        any = any || stale_set.contains(position);
      });
      if (any) {
        for_each_position(span, [&](const SheetPosition &position) {
          stale_set.insert(position);
        });
      }
    }
  }
  std::vector<SheetPosition> ordered;
  for (const SheetPosition &position : stale_set) {
    if (const auto formula = formulas.find(position);
        formula != formulas.end() && !formula->second.output) {
      ordered.push_back(position);
    }
  }
  std::ranges::sort(ordered);

  // every result is computed before any is written: the source reads the
  // results the file caches
  formula::Recalculator cells(&source, recalculating(source.settings()),
                              &formulas, {stale_set.begin(), stale_set.end()});
  struct Computed final {
    SheetPosition position{};
    std::optional<formula::Value> before{};
    std::optional<formula::Value> value{};
  };
  std::vector<Computed> computed;
  const auto compute_all = [&] {
    computed.clear();
    computed.reserve(ordered.size());
    for (const SheetPosition &position : ordered) {
      computed.push_back(
          Computed{position, source.cell(position), cells.compute(position)});
      // the cells an array formula fills, which its own cell computed
      if (const formula::FormulaCell &formula = formulas.at(position);
          formula.array.has_value()) {
        for_each_position(*formula.array, [&](const SheetPosition &output) {
          if (output != position) {
            computed.push_back(
                Computed{output, source.cell(output), cells.cell(output)});
          }
        });
      }
    }
  };
  compute_all();
  // a cycle computes where the document's settings say so, and then what
  // reads it
  if (cells.iterate()) {
    compute_all();
  }

  for (const auto &[position, before, value] : computed) {
    const formula::FormulaCell &formula = formulas.at(position);
    const ElementIdentifier sheet_id =
        source.sheets()[position.sheet].identifier();
    abstract::SheetEditor *sheet = editor->sheet_editor(sheet_id);
    const auto set = [&](const CellValue &cell_value) {
      if (sheet == nullptr) {
        throw UnsupportedOperation();
      }
      if (formula.output) {
        sheet->sheet_set_array_result(sheet_id, position.cell.column,
                                      position.cell.row, cell_value);
      } else {
        sheet->sheet_set_result(sheet_id, position.cell.column,
                                position.cell.row, cell_value);
      }
    };
    if (!value.has_value()) {
      const SheetPosition &owner = formula.output && formula.array.has_value()
                                       ? formula.array->first
                                       : position;
      (cells.is_circular(owner) ? result.circular : result.unevaluated)
          .push_back(position);
      // the result the file caches is stale, where the file can drop it
      try {
        set(CellValue(ValueType::unknown));
      } catch (const UnsupportedOperation &) {
        continue;
      }
      continue;
    }
    try {
      set(cell_value_of(*value));
    } catch (const UnsupportedOperation &) {
      result.unevaluated.push_back(position);
      continue;
    }
    if (before != value) {
      result.changed.push_back(position);
    }
  }

  edits.forget();
  return result;
}

} // namespace odr
