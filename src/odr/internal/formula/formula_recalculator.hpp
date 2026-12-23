#pragma once

#include <odr/sheet_position.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/formula/formula_evaluator.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/formula/formula_value.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace odr::internal::formula {

/// The cells one formula stands for: a repeat, or an array formula's range.
struct FormulaSpan final {
  SheetPosition first{};
  TableDimensions size{};
  bool array{false};
};

/// Calls @p visit with every position of @p span.
template <typename Visit>
void for_each_position(const FormulaSpan &span, const Visit &visit) {
  for (std::uint32_t row = 0; row < span.size.rows; ++row) {
    for (std::uint32_t column = 0; column < span.size.columns; ++column) {
      visit(SheetPosition(span.first.sheet, span.first.cell.column + column,
                          span.first.cell.row + row));
    }
  }
}

/// A formula cell, and what it states.
struct FormulaCell final {
  std::optional<Node> node{};
  /// Whether a repeat stands for the cell, which the evaluator cannot
  /// compute apart from the rest of the span.
  bool spanned{false};
  /// Whether the cell is one an array formula fills, not the formula's own.
  bool output{false};
  /// The range of the array formula that fills the cell.
  std::optional<FormulaSpan> array{};
};

/// Computes the stale formula cells on demand and reads every other one as
/// the source holds it.
class Recalculator final {
public:
  /// @p depth_limit is how deep one evaluation nests in another; `compute`
  /// resolves a deeper chain from its far end. The source and the formulas
  /// outlive this.
  Recalculator(const CellSource *base, Settings settings,
               const std::unordered_map<SheetPosition, FormulaCell> *formulas,
               std::unordered_set<SheetPosition> stale,
               std::size_t depth_limit = 64);
  Recalculator(const Recalculator &) = delete;
  Recalculator(Recalculator &&) = delete;
  Recalculator &operator=(const Recalculator &) = delete;
  Recalculator &operator=(Recalculator &&) = delete;
  ~Recalculator() = default;

  [[nodiscard]] std::optional<Value>
  cell(const SheetPosition &position) noexcept;

  [[nodiscard]] bool is_circular(const SheetPosition &position) const;

  /// Computes deep chains in bounded chunks, retaining their ancestors for
  /// cycle detection across the depth limit.
  std::optional<Value> compute(const SheetPosition &position);

  /// Computes the cycles the first pass met as the document's settings state:
  /// each of their cells in reading order, from what the source holds for it,
  /// until none changes by the difference. Each result is computed again after
  /// it. False where the document computes no cycle, or meets none.
  bool iterate();

private:
  /// The cells of @p cells that read each other, each group after the groups
  /// it reads (Kosaraju). A cell that may read any cell reads all of them.
  [[nodiscard]] std::vector<std::vector<SheetPosition>>
  cycles(const std::vector<SheetPosition> &cells) const;

  /// One group of @p cycle cells, swept as @p iteration states.
  void iterate(const std::vector<SheetPosition> &cycle,
               const Iteration &iteration);

  /// Drops every result computed so far, so each is computed again.
  void forget();

  /// Notes what @p result puts in each cell of @p span past its first, and
  /// gives what it puts in the first.
  std::optional<Value> fill(const FormulaSpan &span,
                            const std::optional<Matrix> &result);

  [[nodiscard]] bool holds_stale(const Area &area) const;

  /// What a formula reads: the cells, a stale one computed where it is read.
  class Cells final : public CellSource {
  public:
    explicit Cells(Recalculator *recalculator);

    [[nodiscard]] std::optional<std::uint32_t>
    sheet(std::string_view name) const noexcept override;
    [[nodiscard]] bool
    is_missing_sheet(std::string_view name) const noexcept override;
    [[nodiscard]] std::optional<Value>
    cell(const SheetPosition &position) const noexcept override;
    [[nodiscard]] TableDimensions
    extent(std::uint32_t sheet) const noexcept override;
    /// A stale cell is computed where its position is read, so an area holding
    /// one is read position by position.
    [[nodiscard]] Result<void> for_each_cell(
        const Area &area,
        const std::function<Result<void>(const SheetPosition &,
                                         const std::optional<Value> &)> &visit)
        const noexcept override;
    [[nodiscard]] std::optional<std::uint32_t>
    external_sheet(std::string_view document,
                   std::string_view sheet) const noexcept override;
    [[nodiscard]] std::optional<Node>
    name(std::string_view name, std::uint32_t sheet) const noexcept override;

  private:
    Recalculator *m_recalculator{nullptr};
  };

  const CellSource *m_base{nullptr};
  Settings m_settings;
  const std::unordered_map<SheetPosition, FormulaCell> *m_formulas{nullptr};
  std::unordered_set<SheetPosition> m_stale;
  std::size_t m_depth_limit{0};
  /// The stale positions in reading order.
  std::vector<SheetPosition> m_stale_ordered;
  std::unordered_map<SheetPosition, std::optional<Value>> m_results;
  std::vector<SheetPosition> m_stack;
  std::vector<SheetPosition> m_ancestors;
  std::vector<SheetPosition> m_frontier_path;
  std::unordered_set<SheetPosition> m_circular;
  /// The values a cycle's cells took, which the document's settings computed.
  std::unordered_map<SheetPosition, std::optional<Value>> m_iterated;
  std::optional<SheetPosition> m_frontier;
  Cells m_cells{this};
};

} // namespace odr::internal::formula
