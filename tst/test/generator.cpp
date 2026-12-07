#include "test_common.hpp"

#include "mkn/kul/generator.hpp"

#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

mkn::kul::Generator<int> count(int const n, int& started) {
  ++started;
  for (int i = 0; i < n; ++i) co_yield i;
}

mkn::kul::Generator<int> throws_after(int const n) {
  for (int i = 0; i < n; ++i) co_yield i;
  throw std::runtime_error{"after"};
}

}  // namespace

static_assert(std::ranges::input_range<mkn::kul::Generator<int>>);
static_assert(std::ranges::view<mkn::kul::Generator<int>>);

TEST(Generator, runsNothingUntilBegin) {
  int started = 0;
  auto gen = count(3, started);
  EXPECT_EQ(started, 0);
  std::vector<int> seen;
  for (auto const i : gen) seen.push_back(i);
  EXPECT_EQ(started, 1);
  EXPECT_EQ(seen, (std::vector<int>{0, 1, 2}));
}

TEST(Generator, emptyYieldsNothing) {
  int started = 0;
  auto gen = count(0, started);
  EXPECT_EQ(gen.begin(), gen.end());
  EXPECT_EQ(started, 1);
}

TEST(Generator, rethrowsWhereResumed) {
  std::vector<int> seen;
  auto gen = throws_after(2);
  EXPECT_THROW(
      {
        for (auto const i : gen) seen.push_back(i);
      },
      std::runtime_error);
  EXPECT_EQ(seen, (std::vector<int>{0, 1}));
}

TEST(Generator, movesItsCoroutine) {
  int started = 0;
  auto a = count(2, started);
  auto b = std::move(a);
  std::vector<int> seen;
  for (auto const i : b) seen.push_back(i);
  EXPECT_EQ(seen, (std::vector<int>{0, 1}));
  EXPECT_EQ(a.begin(), a.end());  // NOLINT(bugprone-use-after-move): moved from, empty
}

TEST(Generator, composesWithViews) {
  int started = 0;
  std::vector<int> seen;
  for (auto const i : count(6, started) | std::views::filter([](int i) { return i % 2; }))
    seen.push_back(i);
  EXPECT_EQ(seen, (std::vector<int>{1, 3, 5}));
}
