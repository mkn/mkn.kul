
#include "test_common.hpp"

#include "mkn/kul/span/floating.hpp"

#include <random>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace {
using Layout = mkn::kul::FloatingSpanLayout<>;
using Move = Layout::Move;
static_assert(std::is_trivially_copyable_v<Layout::View>);  // a kernel's capture

// the values the layout places: each slot its span's id, -1 free; moves carried out as an owner
//  of columns would
struct Block {
  std::vector<int> slots;
  void layout(std::vector<Move> const& moves, std::size_t const capacity) {
    std::vector<int> next(capacity, -1);
    for (auto const& m : moves)
      for (std::size_t i = 0; i < m.count; ++i) next[m.to + i] = slots[m.from + i];
    slots = next;
  }
  void slide(std::vector<Move> const& moves) {
    for (auto const& m : moves)
      for (std::size_t i = 0; i < m.count; ++i)
        slots[m.to + i] = slots[m.from + i], slots[m.from + i] = -1;
  }
  void check(Layout const& l) const {
    ASSERT_EQ(slots.size(), l.capacity());
    std::size_t used = 0;
    for (auto const s : slots) used += s >= 0;
    EXPECT_EQ(used, l.values());
    for (std::size_t k = 0; k < l.spans(); ++k)
      for (std::size_t i = l.start(k); i < l.start(k) + l.size(k); ++i)
        EXPECT_EQ(slots[i], static_cast<int>(k)) << i;
  }
};

// sizes[k] values in span k, gaps[k] free slots after each
Layout filled(Block& b, std::vector<std::uint32_t> const& sizes,
              std::vector<std::uint32_t> const& gaps) {
  Layout l(sizes.size());
  for (std::size_t k = 0; k < sizes.size(); ++k) l.expect(k, sizes[k]);
  std::vector<Move> slides;
  EXPECT_FALSE(l.reserve(slides));  // no block yet
  {
    auto const moves = l.layout();  // capacity() after it
    b.layout(moves, l.capacity());
  }
  for (std::size_t k = 0; k < sizes.size(); ++k)
    for (std::size_t i = 0; i < sizes[k]; ++i) b.slots[l.claim(k)] = static_cast<int>(k);
  {
    auto const moves = l.layout(gaps.data());  // capacity() after it
    b.layout(moves, l.capacity());
  }
  return l;
}
}  // namespace

TEST(FloatingSpanLayout, split_arrivals) {
  EXPECT_EQ(mkn::kul::split_arrivals(3, 4, 4), (std::array<std::size_t, 2>{2, 1}));
  EXPECT_EQ(mkn::kul::split_arrivals(3, 0, 4), (std::array<std::size_t, 2>{0, 3}));
  EXPECT_EQ(mkn::kul::split_arrivals(3, 5, 0), (std::array<std::size_t, 2>{3, 0}));
  EXPECT_EQ(mkn::kul::split_arrivals(4, 1, 6), (std::array<std::size_t, 2>{0, 4}));
}

TEST(FloatingSpanLayout, laid_out_from_empty) {
  Block b;
  auto const l = filled(b, {3, 0, 2, 0}, {2, 2, 2, 2});
  EXPECT_EQ(l.capacity(), 13u);
  EXPECT_EQ(l.start(0), 0u);
  EXPECT_EQ(l.start(2), 7u);
  b.check(l);
}

TEST(FloatingSpanLayout, arrivals_in_head_and_tail_room) {
  Block b;
  auto l = filled(b, {3, 0, 2, 0}, {2, 2, 2, 2});
  l.expect(2, 3);
  std::vector<Move> slides;
  ASSERT_TRUE(l.reserve(slides));
  EXPECT_TRUE(slides.empty());
  EXPECT_EQ(l.head_room(2), 2u);  // 4 free before, 4 after: the even split
  EXPECT_EQ(l.tail_room(2), 1u);
  auto const t = l.take(2, 3);
  for (std::size_t i = 0; i < t.head_n; ++i) b.slots[t.head_at + i] = 2;
  for (std::size_t i = 0; i < t.tail_n; ++i) b.slots[t.tail_at + i] = 2;
  EXPECT_EQ(l.size(2), 5u);
  b.check(l);
  l.expect(1, 2);  // an empty span: its place in the room it has
  ASSERT_TRUE(l.reserve(slides));
  b.slots[l.claim(1)] = 1, b.slots[l.claim(1)] = 1;
  b.check(l);
}

TEST(FloatingSpanLayout, neighbours_slid) {
  Block b;
  auto l = filled(b, {2, 2, 2}, {0, 0, 3});
  l.expect(0, 1);  // no room after span 0: span 1 slides, span 2 first to make it room
  std::vector<Move> slides;
  ASSERT_TRUE(l.reserve(slides));
  EXPECT_EQ(slides, (std::vector<Move>{{4, 6, 1}, {2, 4, 1}}));
  b.slide(slides);
  b.slots[l.claim(0)] = 0;
  b.check(l);
}

TEST(FloatingSpanLayout, laid_out_when_short) {
  Block b;
  auto l = filled(b, {2, 2, 2}, {0, 0, 3});
  l.expect(1, 50);
  std::vector<Move> slides;
  ASSERT_FALSE(l.reserve(slides));
  b.slide(slides);
  {
    auto const moves = l.layout();  // capacity() after it
    b.layout(moves, l.capacity());
  }
  EXPECT_EQ(l.tail_room(1), 50u);
  for (std::size_t i = 0; i < 50; ++i) b.slots[l.claim(1)] = 1;
  EXPECT_EQ(l.size(1), 52u);
  b.check(l);
}

// random arrivals, takes, clears and layouts: every step's values where the layout says
TEST(FloatingSpanLayout, random_steps) {
  std::mt19937 rng{7};
  auto const pick = [&](std::size_t const n) {
    return std::uniform_int_distribution<std::size_t>{0, n - 1}(rng);
  };
  Block b;
  std::size_t constexpr spans = 24;
  std::vector<std::uint32_t> gaps(spans);
  for (auto& g : gaps) g = static_cast<std::uint32_t>(pick(3));
  auto l = filled(b, std::vector<std::uint32_t>(spans, 2), gaps);
  std::size_t laid_out = 0, slid = 0;
  for (std::size_t step = 0; step < 2000; ++step) {
    switch (pick(10)) {
      case 0: {  // a span emptied
        auto const k = pick(spans);
        for (std::size_t i = l.start(k); i < l.start(k) + l.size(k); ++i) b.slots[i] = -1;
        l.clear(k);
        break;
      }
      case 1: {  // laid out again, new gaps
        for (auto& g : gaps) g = static_cast<std::uint32_t>(pick(4));
        auto const moves = l.layout(gaps.data());
        b.layout(moves, l.capacity());
        break;
      }
      default: {  // arrivals in a few spans, claimed one by one or taken together
        std::vector<std::size_t> into(1 + pick(4)), n(into.size());
        for (std::size_t j = 0; j < into.size(); ++j)
          l.expect(into[j] = pick(spans), n[j] = 1 + pick(5));
        std::vector<Move> slides;
        if (!l.reserve(slides)) {
          b.slide(slides);
          auto const moves = l.layout(gaps.data());
          b.layout(moves, l.capacity());
          ++laid_out;
        } else
          b.slide(slides);
        slid += slides.size();
        for (std::size_t j = 0; j < into.size(); ++j) {
          auto const k = into[j];
          if (pick(2))
            for (std::size_t i = 0; i < n[j]; ++i) b.slots[l.claim(k)] = static_cast<int>(k);
          else {
            auto const t = l.take(k, n[j]);
            for (std::size_t i = 0; i < t.head_n; ++i) b.slots[t.head_at + i] = static_cast<int>(k);
            for (std::size_t i = 0; i < t.tail_n; ++i) b.slots[t.tail_at + i] = static_cast<int>(k);
          }
        }
      }
    }
    b.check(l);
    if (::testing::Test::HasFailure()) FAIL() << "step " << step;
  }
  EXPECT_GT(laid_out, 0u);  // both paths taken
  EXPECT_GT(slid, 0u);
}
