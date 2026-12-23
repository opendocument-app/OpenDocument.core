#include <odr/internal/formula/formula_recalculator.hpp>

#include <odr/internal/formula/formula_dependencies.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>
#include <utility>

namespace odr::internal::formula {

namespace {

/// How far apart two steps of a cycle leave a cell: infinite where they
/// change what it is.
double difference(const Value &before, const Value &after) {
  if (before.holds<double>() && after.holds<double>()) {
    return std::abs(after.get<double>() - before.get<double>());
  }
  return before == after ? 0 : std::numeric_limits<double>::infinity();
}

/// In reading order. A heap, as `std::sort` adds 4 KB to the page module.
void sort_positions(std::vector<SheetPosition> &positions) {
  std::ranges::make_heap(positions);
  std::ranges::sort_heap(positions);
}

} // namespace

Recalculator::Recalculator(
    const CellSource *base, Settings settings,
    const std::unordered_map<SheetPosition, FormulaCell> *formulas,
    std::vector<SheetPosition> stale, const std::size_t depth_limit)
    : m_base{base}, m_settings{std::move(settings)}, m_formulas{formulas},
      m_stale{std::move(stale)}, m_depth_limit{depth_limit} {
  sort_positions(m_stale);
}

std::optional<Value>
Recalculator::cell(const SheetPosition &position) noexcept {
  const auto formula = m_formulas->find(position);
  if (formula == m_formulas->end() ||
      !std::ranges::binary_search(m_stale, position)) {
    return m_base->cell(position);
  }
  if (const auto iterated = m_iterated.find(position);
      iterated != m_iterated.end()) {
    return iterated->second;
  }
  if (const auto known = m_results.find(position); known != m_results.end()) {
    return known->second;
  }
  if (const auto busy = std::ranges::find(m_ancestors, position);
      busy != m_ancestors.end()) {
    m_circular.insert(busy, m_ancestors.end());
    m_circular.insert(m_stack.begin(), m_stack.end());
    return std::nullopt;
  }
  if (const auto busy = std::ranges::find(m_stack, position);
      busy != m_stack.end()) {
    m_circular.insert(busy, m_stack.end());
    return std::nullopt;
  }
  const FormulaCell &entry = formula->second;
  if (entry.output && entry.array.has_value()) {
    // the formula's own cell computes the whole range
    static_cast<void>(cell(entry.array->first));
    const auto known = m_results.find(position);
    return known != m_results.end() ? known->second : std::nullopt;
  }
  if (!entry.node.has_value() || entry.spanned) {
    m_results.emplace(position, std::nullopt);
    return std::nullopt;
  }
  if (m_stack.size() >= m_depth_limit) {
    if (!m_frontier.has_value()) {
      m_frontier = position;
      m_frontier_path = m_stack;
    }
    return std::nullopt;
  }
  m_stack.push_back(position);
  const std::optional<Value> result =
      entry.array.has_value()
          ? fill(*entry.array,
                 evaluate_array(*entry.node, position, m_cells, m_settings))
          : evaluate(*entry.node, position, m_cells, m_settings);
  m_stack.pop_back();
  // a result the depth limit cut short is computed again
  if (!m_frontier.has_value()) {
    m_results.emplace(position, result);
  }
  return result;
}

bool Recalculator::is_circular(const SheetPosition &position) const {
  return m_circular.contains(position);
}

std::optional<Value> Recalculator::compute(const SheetPosition &position) {
  std::vector<std::pair<SheetPosition, std::size_t>> pending{{position, 0}};
  while (true) {
    const std::optional<Value> result = cell(pending.back().first);
    if (const auto frontier = std::exchange(m_frontier, std::nullopt);
        frontier.has_value()) {
      const std::size_t previous = m_ancestors.size();
      m_ancestors.insert(m_ancestors.end(), m_frontier_path.begin(),
                         m_frontier_path.end());
      pending.emplace_back(*frontier, previous);
    } else {
      m_ancestors.resize(pending.back().second);
      pending.pop_back();
      if (pending.empty()) {
        return result;
      }
    }
  }
}

bool Recalculator::iterate() {
  if (!m_settings.iteration.has_value() || m_circular.empty()) {
    return false;
  }
  std::vector<SheetPosition> cells(m_circular.begin(), m_circular.end());
  sort_positions(cells);
  for (const SheetPosition &position : cells) {
    const std::optional<Value> held = m_base->cell(position);
    m_iterated[position] =
        held.has_value() && !held->holds<Empty>() ? *held : Value{0.0};
  }
  for (const std::vector<SheetPosition> &cycle : cycles(cells)) {
    iterate(cycle, *m_settings.iteration);
  }
  forget();
  return true;
}

std::vector<std::vector<SheetPosition>>
Recalculator::cycles(const std::vector<SheetPosition> &cells) const {
  const std::size_t count = cells.size();
  std::vector<std::vector<std::size_t>> reads(count);
  std::vector<std::vector<std::size_t>> readers(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::optional<Node> &node = m_formulas->at(cells[i]).node;
    const References read =
        node.has_value() ? references(*node) : References{{}, false};
    for (std::size_t j = 0; j < count; ++j) {
      const bool reached =
          !read.complete ||
          std::ranges::any_of(read.extents, [&](const Extent &x) {
            if (x.document.has_value()) {
              return false;
            }
            const std::optional<std::uint32_t> sheet =
                x.sheet.has_value() ? m_base->sheet(*x.sheet)
                                    : std::optional(cells[i].sheet);
            return sheet == cells[j].sheet && x.range.contains(cells[j].cell);
          });
      if (reached) {
        reads[i].push_back(j);
        readers[j].push_back(i);
      }
    }
  }
  // the finishing order over what each cell reads, then groups over who
  // reads it, latest finished first: that gives the groups nothing reads
  // first, so the list turns over at the end
  std::vector<std::size_t> finished;
  std::vector<bool> seen(count, false);
  for (std::size_t start = 0; start < count; ++start) {
    if (seen[start]) {
      continue;
    }
    std::vector<std::pair<std::size_t, std::size_t>> stack{{start, 0}};
    seen[start] = true;
    while (!stack.empty()) {
      auto &[i, next] = stack.back();
      if (next < reads[i].size()) {
        const std::size_t j = reads[i][next++];
        if (!seen[j]) {
          seen[j] = true;
          stack.emplace_back(j, 0);
        }
      } else {
        finished.push_back(i);
        stack.pop_back();
      }
    }
  }
  std::vector<std::vector<SheetPosition>> result;
  std::vector<bool> placed(count, false);
  for (const std::size_t start : std::views::reverse(finished)) {
    if (placed[start]) {
      continue;
    }
    std::vector<SheetPosition> group;
    std::vector<std::size_t> stack{start};
    placed[start] = true;
    while (!stack.empty()) {
      const std::size_t i = stack.back();
      stack.pop_back();
      group.push_back(cells[i]);
      for (const std::size_t j : readers[i]) {
        if (!placed[j]) {
          placed[j] = true;
          stack.push_back(j);
        }
      }
    }
    sort_positions(group);
    result.push_back(std::move(group));
  }
  std::ranges::reverse(result);
  return result;
}

void Recalculator::iterate(const std::vector<SheetPosition> &cycle,
                           const Iteration &iteration) {
  bool converged = false;
  bool answered = true;
  for (std::uint32_t step = 0; step < iteration.steps && !converged && answered;
       ++step) {
    double change = 0;
    for (const SheetPosition &position : cycle) {
      // what reads a cell of the cycle reads this step's value
      forget();
      const FormulaCell &entry = m_formulas->at(position);
      std::optional<Value> value =
          entry.node.has_value() && !entry.spanned && !entry.array.has_value()
              ? evaluate(*entry.node, position, m_cells, m_settings)
              : std::nullopt;
      std::optional<Value> &previous = m_iterated[position];
      if (!value.has_value() || !previous.has_value()) {
        answered = false;
        break;
      }
      change = std::max(change, difference(*previous, *value));
      previous = std::move(value);
    }
    converged = answered && change < iteration.difference;
  }
  // LibreOffice states `Err:523` for a cycle that does not converge, which
  // a file cannot hold, and Excel keeps what the last step computed
  const bool kept =
      converged || (answered && m_settings.dialect == Dialect::excel);
  for (const SheetPosition &position : cycle) {
    if (kept) {
      m_circular.erase(position);
    } else {
      m_iterated[position] = std::nullopt;
    }
  }
}

void Recalculator::forget() {
  m_results.clear();
  m_stack.clear();
  m_ancestors.clear();
  m_frontier_path.clear();
  m_frontier.reset();
}

std::optional<Value> Recalculator::fill(const FormulaSpan &span,
                                        const std::optional<Matrix> &result) {
  if (m_frontier.has_value()) {
    return std::nullopt; // cut short, so computed again
  }
  for_each_position(span, [&](const SheetPosition &position) {
    if (position != span.first) {
      m_results.emplace(
          position,
          result.has_value()
              ? std::optional(spread(
                    *result, position.cell.column - span.first.cell.column,
                    position.cell.row - span.first.cell.row))
              : std::nullopt);
    }
  });
  return result.has_value() ? std::optional(spread(*result, 0, 0))
                            : std::nullopt;
}

bool Recalculator::holds_stale(const Area &area) const {
  const TablePosition &from = area.range.from();
  const TablePosition &to = area.range.to();
  for (auto it = std::ranges::lower_bound(
           m_stale, SheetPosition(area.sheet, 0, from.row));
       it != m_stale.end() && it->sheet == area.sheet && it->cell.row <= to.row;
       ++it) {
    if (it->cell.column >= from.column && it->cell.column <= to.column) {
      return true;
    }
  }
  return false;
}

Recalculator::Cells::Cells(Recalculator *recalculator)
    : m_recalculator{recalculator} {}

std::optional<std::uint32_t>
Recalculator::Cells::sheet(const std::string_view name) const noexcept {
  return m_recalculator->m_base->sheet(name);
}

bool Recalculator::Cells::is_missing_sheet(
    const std::string_view name) const noexcept {
  return m_recalculator->m_base->is_missing_sheet(name);
}

std::optional<Value>
Recalculator::Cells::cell(const SheetPosition &position) const noexcept {
  return m_recalculator->cell(position);
}

TableDimensions
Recalculator::Cells::extent(const std::uint32_t sheet) const noexcept {
  return m_recalculator->m_base->extent(sheet);
}

Result<void> Recalculator::Cells::for_each_cell(
    const Area &area,
    const std::function<Result<void>(const SheetPosition &,
                                     const std::optional<Value> &)> &visit)
    const noexcept {
  if (m_recalculator->holds_stale(area)) {
    return CellSource::for_each_cell(area, visit);
  }
  return m_recalculator->m_base->for_each_cell(area, visit);
}

std::optional<std::uint32_t> Recalculator::Cells::external_sheet(
    const std::string_view document,
    const std::string_view sheet) const noexcept {
  return m_recalculator->m_base->external_sheet(document, sheet);
}

std::optional<Node>
Recalculator::Cells::name(const std::string_view name,
                          const std::uint32_t sheet) const noexcept {
  return m_recalculator->m_base->name(name, sheet);
}

} // namespace odr::internal::formula
