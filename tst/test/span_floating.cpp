
#include "test_common.hpp"

#include "mkn/kul/span/floating.hpp"

#include <memory>
#include <random>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace {
using Layout = mkn::kul::FloatingSpanLayout<>;
using Move = Layout::Move;
using Moves = Layout::Moves;
static_assert(std::is_trivially_copyable_v<Layout::View>);  // a kernel's capture

// an allocator override shaped as mkn::gpu's (an alignment after T, defaulted): the arrays and
//  the moves its
template <typename T, std::int32_t alignment = 32>
struct Counted : std::allocator<T> {
  static inline std::size_t allocations = 0;
  Counted() = default;
  template <typename U>
  Counted(Counted<U, alignment> const&) {}
  template <typename U>
  struct rebind {
    using other = Counted<U, alignment>;
  };
  T* allocate(std::size_t const n) {
    ++allocations;
    return std::allocator<T>::allocate(n);
  }
};
static_assert(std::is_same_v<
              mkn::kul::FloatingSpanLayout<std::uint32_t, Counted>::Moves,
              std::vector<mkn::kul::FloatingSpanMove<>, Counted<mkn::kul::FloatingSpanMove<>>>>);

// the values the layout places: each slot its span's id, -1 free; moves carried out as an owner
//  of columns would
struct Block {
  std::vector<int> slots;
  void layout(Moves const& moves, std::size_t const capacity) {
    std::vector<int> next(capacity, -1);
    for (auto const& m : moves)
      for (std::size_t i = 0; i < m.count; ++i) next[m.to + i] = slots[m.from + i];
    slots = next;
  }
  void slide(Moves const& moves) {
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
  Moves slides;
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
  Moves slides;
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
  Moves slides;
  ASSERT_TRUE(l.reserve(slides));
  EXPECT_EQ(slides, (Moves{{4, 6, 1}, {2, 4, 1}}));
  b.slide(slides);
  b.slots[l.claim(0)] = 0;
  b.check(l);
}

TEST(FloatingSpanLayout, laid_out_when_short) {
  Block b;
  auto l = filled(b, {2, 2, 2}, {0, 0, 3});
  l.expect(1, 50);
  Moves slides;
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
  std::mt19937 rng{7};  // NOLINT(bugprone-random-generator-seed): a failing step reproduces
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
        Moves slides;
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

// an allocator's steps: floating_span_ops specialised for it, here counting and the host's
template <>
struct mkn::kul::floating_span_ops<std::uint32_t, Counted> : FloatingSpanHostOps<> {
  static inline std::size_t reserves = 0, layouts = 0;
  template <typename Moves>
  static bool reserve(FloatingSpanState<>& state, Moves& slides) {
    ++reserves;
    return FloatingSpanHostOps<>::reserve(state, slides);
  }
  template <typename Moves>
  static void layout(FloatingSpanState<>& state, std::uint32_t const* gaps, Moves& moves) {
    ++layouts;
    FloatingSpanHostOps<>::layout(state, gaps, moves);
  }
};

TEST(FloatingSpanLayout, allocator_override) {
  using Ops = mkn::kul::floating_span_ops<std::uint32_t, Counted>;
  mkn::kul::FloatingSpanLayout<std::uint32_t, Counted> l(3);
  EXPECT_GT(Counted<std::uint32_t>::allocations, 0u);  // the per span arrays
  l.expect(1, 4);
  decltype(l)::Moves slides;
  EXPECT_FALSE(l.reserve(slides));
  auto const moves = l.layout();  // a Counted vector of moves
  EXPECT_EQ(Ops::reserves, 1u);   // the steps the specialisation's
  EXPECT_EQ(Ops::layouts, 1u);
  EXPECT_TRUE(moves.empty());
  EXPECT_EQ(l.capacity(), 4u);
  EXPECT_EQ(l.claim(1), 0u);
  EXPECT_EQ(l.view().size(1), 1u);
}

// steps given: a reserve another's work does (a kernel of the owner's): nothing here
struct ReservedElsewhere : mkn::kul::FloatingSpanHostOps<> {
  template <typename Moves>
  static bool reserve(mkn::kul::FloatingSpanState<>& /*state*/, Moves& /*slides*/) {
    return true;
  }
};

TEST(FloatingSpanLayout, ops_given) {
  mkn::kul::FloatingSpanLayout<std::uint32_t, std::allocator, ReservedElsewhere> l(2);
  l.expect(0, 3);
  decltype(l)::Moves slides;
  EXPECT_TRUE(l.reserve(slides));  // nothing reserved: the host's would have said short
  EXPECT_EQ(l.tail_room(0), 0u);
  EXPECT_TRUE(l.layout().empty());  // the host's: no values to move
  EXPECT_EQ(l.capacity(), 3u);
  EXPECT_EQ(l.tail_room(0), 3u);
}
