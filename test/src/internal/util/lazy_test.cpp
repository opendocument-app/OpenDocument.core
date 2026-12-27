#include <odr/internal/util/lazy.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include <gtest/gtest.h>

using odr::internal::util::Lazy;

TEST(Lazy, makes_an_empty_optional_once) {
  int made = 0;
  const Lazy<std::optional<int>> lazy;
  const auto make = [&made] {
    ++made;
    return std::nullopt;
  };
  EXPECT_EQ(lazy.get(make), std::nullopt);
  EXPECT_EQ(lazy.get(make), std::nullopt);
  EXPECT_EQ(made, 1);
}

TEST(Lazy, a_throw_leaves_it_to_the_next_get) {
  const Lazy<int> lazy;
  EXPECT_THROW(std::ignore =
                   lazy.get([]() -> int { throw std::runtime_error(""); }),
               std::runtime_error);
  EXPECT_EQ(lazy.get([] { return 1; }), 1);
}

TEST(Lazy, a_move_takes_a_made_value_over) {
  Lazy<std::string> made;
  std::ignore = made.get([] { return "a"; });
  const Lazy<std::string> taken = std::move(made);
  EXPECT_EQ(taken.get([] { return "b"; }), "a");

  Lazy<std::string> unmade;
  const Lazy<std::string> later = std::move(unmade);
  EXPECT_EQ(later.get([] { return "b"; }), "b");
}
