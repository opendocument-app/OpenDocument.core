#include <odr/internal/util/boxed.hpp>

#include <gtest/gtest.h>

#include <string>
#include <utility>

using odr::internal::util::Boxed;

TEST(Boxed, a_copy_does_not_share_the_value) {
  const Boxed<std::string> original(std::string("a"));
  Boxed<std::string> copy = original;
  *copy += "b";
  EXPECT_EQ(*original, "a");
  EXPECT_EQ(*copy, "ab");

  copy = original;
  EXPECT_EQ(*copy, "a");
}

TEST(Boxed, a_move_keeps_the_value) {
  Boxed<std::string> original(std::string("a"));
  const Boxed<std::string> moved = std::move(original);
  EXPECT_EQ(*moved, "a");
}
