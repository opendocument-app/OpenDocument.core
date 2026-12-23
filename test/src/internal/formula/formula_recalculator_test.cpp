#include "formula_test_util.hpp"

#include <odr/internal/formula/formula_recalculator.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace odr::test::formula {

namespace {

/// Stale formula cells of `s` by their row in column B, over the @p base.
class Sheet final {
public:
  explicit Sheet(const Cells &base, Settings settings = {})
      : m_base{base}, m_settings{std::move(settings)} {}

  void formula(const std::uint32_t row, const std::string &text) {
    const SheetPosition position(0, 1, row);
    m_formulas[position].node = parse(text, Syntax::ooxml);
    m_stale.insert(position);
  }

  [[nodiscard]] Recalculator recalculator() const {
    return Recalculator(&m_base, m_settings, &m_formulas, m_stale, 4);
  }

private:
  Cells m_base;
  Settings m_settings;
  std::unordered_map<SheetPosition, FormulaCell> m_formulas;
  std::unordered_set<SheetPosition> m_stale;
};

SheetPosition in_b(const std::uint32_t row) { return {0, 1, row}; }

} // namespace

TEST(FormulaRecalculator, a_chain_past_the_depth_limit) {
  Sheet sheet{Cells{}};
  sheet.formula(0, "1");
  for (std::uint32_t row = 1; row < 50; ++row) {
    sheet.formula(row, "B" + std::to_string(row) + "+1");
  }
  Recalculator recalculator = sheet.recalculator();
  EXPECT_EQ(recalculator.compute(in_b(49)), Value{50.0});
  EXPECT_FALSE(recalculator.is_circular(in_b(49)));
}

TEST(FormulaRecalculator, a_cycle_past_the_depth_limit_has_no_result) {
  Sheet sheet{Cells{}};
  sheet.formula(0, "B10");
  for (std::uint32_t row = 1; row < 10; ++row) {
    sheet.formula(row, "B" + std::to_string(row) + "+1");
  }
  Recalculator recalculator = sheet.recalculator();
  EXPECT_EQ(recalculator.compute(in_b(9)), std::nullopt);
  EXPECT_TRUE(recalculator.is_circular(in_b(0)));
  EXPECT_FALSE(recalculator.iterate());
}

TEST(FormulaRecalculator, a_cycle_iterates_from_what_the_source_holds) {
  Cells base;
  base.values[in_b(0)] = Value{8.0};
  Sheet sheet{base, Settings{.iteration = Iteration{1, 0.001}}};
  sheet.formula(0, "B1/2");
  sheet.formula(1, "B1+1");
  Recalculator recalculator = sheet.recalculator();
  EXPECT_EQ(recalculator.compute(in_b(1)), std::nullopt);
  EXPECT_TRUE(recalculator.iterate());
  // Excel keeps the last step, and what reads the cycle computes after it
  EXPECT_EQ(recalculator.compute(in_b(0)), Value{4.0});
  EXPECT_EQ(recalculator.compute(in_b(1)), Value{5.0});
}

} // namespace odr::test::formula
