
#include "test_common.hpp"

#include "mkn/kul/span/floating.hpp"

#include <memory>
#include <functional>
#include <random>
#include <tuple>
#include <array>
#include <vector>
#include <span>
#include <new>
#include <limits>
#include <stdexcept>
#include <utility>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace {
using Layout = mkn::kul::FloatingSpanLayout<>;
using Move = Layout::Move;
using Moves = Layout::Moves;
static_assert(std::is_trivially_copyable_v<Layout::View>);  // a kernel's capture

// the values the layout places: each slot its span's id, -1 free; moves carried out as an owner
//  of columns would
struct Block {
  std::vector<int> slots;
  void layout(Moves const& moves, std::size_t const capacity) {
    std::vector<int> next(capacity, -1);
    mkn::kul::carry_out(moves, slots, next);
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
    for (std::size_t k = 0; k < l.spans(); ++k) {
      for (std::size_t i = l.start(k); i < l.start(k) + l.size(k); ++i)
        EXPECT_EQ(slots[i], static_cast<int>(k)) << i;
      // its reservations free: no other span's values in them
      for (std::size_t i = l.start(k) - l.head_room(k); i < l.start(k); ++i)
        EXPECT_EQ(slots[i], -1) << i;
      for (std::size_t i = l.start(k) + l.size(k); i < l.start(k) + l.size(k) + l.tail_room(k); ++i)
        EXPECT_EQ(slots[i], -1) << i;
    }
  }
  // a value of span k inserted (true) or none: no room
  bool insert(Layout& l, std::size_t const k) {
    Moves slides;
    auto const slot = l.insert(k, slides);
    slide(slides);
    if (!slot) return false;
    EXPECT_EQ(slots[*slot], -1);
    slots[*slot] = static_cast<int>(k);
    return true;
  }
  void remove(Layout& l, std::size_t const k, std::size_t const i) {
    auto const m = l.remove(k, i);
    if (m.count) slots[m.to] = slots[m.from];
    slots[m.from] = -1;
  }
};

using Placement = mkn::kul::FloatingSpanPlacement;

// sizes[k] values in span k, gaps[k] free slots after each
Layout filled(Block& b, std::vector<std::uint32_t> const& sizes,
              std::vector<std::uint32_t> const& gaps,
              Placement const placement = Placement::packed) {
  Layout l(sizes.size(), {}, placement);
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
// random arrivals, takes, clears and layouts, placed packed or in regions
void random_steps(Placement const placement) {
  std::mt19937 rng{7};  // NOLINT(bugprone-random-generator-seed): a failing step reproduces
  auto const pick = [&](std::size_t const n) {
    return std::uniform_int_distribution<std::size_t>{0, n - 1}(rng);
  };
  Block b;
  std::size_t constexpr spans = 24;
  std::vector<std::uint32_t> gaps(spans);
  for (auto& g : gaps) g = static_cast<std::uint32_t>(pick(3));
  auto l = filled(b, std::vector<std::uint32_t>(spans, 2), gaps, placement);
  std::vector<std::size_t> pending(spans);  // reserved, not claimed yet: later reserves keep them
  auto const claim = [&](std::size_t const k, std::size_t const n) {
    if (pick(2))
      for (std::size_t i = 0; i < n; ++i) b.slots[l.claim(k)] = static_cast<int>(k);
    else {
      auto const t = l.take(k, n);
      for (std::size_t i = 0; i < t.head_n; ++i) b.slots[t.head_at + i] = static_cast<int>(k);
      for (std::size_t i = 0; i < t.tail_n; ++i) b.slots[t.tail_at + i] = static_cast<int>(k);
    }
    pending[k] -= n;
  };
  std::size_t laid_out = 0, slid = 0, left = 0, inserted = 0, refused = 0, removed = 0;
  for (std::size_t step = 0; step < 4000; ++step) {
    switch (pick(12)) {
      case 0: {  // a span emptied, its reservations claimed first
        auto const k = pick(spans);
        claim(k, pending[k]);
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
      case 2: {  // reservations left from before claimed
        auto const k = pick(spans);
        claim(k, pending[k]);
        break;
      }
      case 3: {  // a value in, reservations standing
        if (b.insert(l, pick(spans)))
          ++inserted;
        else
          ++refused;
        break;
      }
      case 4: {  // a value out
        auto const k = pick(spans);
        if (l.size(k) == 0) break;
        b.remove(l, k, l.start(k) + pick(l.size(k)));
        ++removed;
        break;
      }
      default: {  // arrivals in a few spans, some of them claimed now
        std::vector<std::size_t> into(1 + pick(4));
        for (auto& k : into) {
          auto const n = 1 + pick(5);
          l.expect(k = pick(spans), n);
          pending[k] += n;
        }
        Moves slides;
        bool const fits = l.reserve(slides);
        b.slide(slides);
        slid += slides.size();
        if (!fits) {
          auto const moves = l.layout(gaps.data());
          b.layout(moves, l.capacity());
          ++laid_out;
        }
        for (auto const k : into) {
          auto const n = pick(pending[k] + 1);
          left += pending[k] - n;
          claim(k, n);
        }
      }
    }
    b.check(l);
    if (placement == Placement::regions)  // each span and its reservations in its region
      for (std::size_t k = 0; k < spans; ++k) {
        EXPECT_LE(l.region(k), l.start(k) - l.head_room(k));
        EXPECT_LE(l.start(k) + l.size(k) + l.tail_room(k), l.region(k + 1));
      }
    if (::testing::Test::HasFailure()) FAIL() << "step " << step;
  }
  EXPECT_GT(laid_out, 0u);  // every path taken
  EXPECT_EQ(slid > 0, placement == Placement::packed);
  EXPECT_GT(left, 0u);
  EXPECT_GT(inserted, 0u);
  EXPECT_GT(removed, 0u);
  EXPECT_GT(refused, 0u);
}
TEST(FloatingSpanLayout, random_steps) { random_steps(Placement::packed); }
TEST(FloatingSpanLayout, random_steps_in_regions) { random_steps(Placement::regions); }

// another memory, as a library with it (mkn::gpu) defines it beside its allocators: here
//  accessible (the host's steps by default), from a counting allocator; and one the host does
//  not access, its steps given (counted, the host's here)
template <typename T>
struct Counted : std::allocator<T> {
  static inline std::size_t allocations = 0;
  Counted() = default;
  template <typename U>
  Counted(Counted<U> const&) {}
  template <typename U>
  struct rebind {
    using other = Counted<U>;
  };
  T* allocate(std::size_t const n) {
    ++allocations;
    return std::allocator<T>::allocate(n);
  }
};
struct CountedMemory {
  template <typename T>
  using allocator = Counted<T>;
  static constexpr bool local = false;
  static constexpr bool accessible = true;
};
struct Inaccessible : CountedMemory {
  static constexpr bool accessible = false;
};
struct CountedOps : mkn::kul::FloatingSpanHostOps<> {
  static inline std::size_t reserves = 0, layouts = 0;
  template <typename Moves>
  static bool reserve(mkn::kul::FloatingSpanState<>& state, Moves& slides) {
    ++reserves;
    return FloatingSpanHostOps::reserve(state, slides);
  }
  template <typename Moves>
  static void layout(mkn::kul::FloatingSpanState<>& state, std::uint32_t const* gaps,
                     Moves& moves) {
    ++layouts;
    FloatingSpanHostOps::layout(state, gaps, moves);
  }
};

// local memory the host does not access: invalid
struct LocalInaccessible : mkn::kul::HostMemory {
  static constexpr bool accessible = false;
};
static_assert(mkn::kul::FloatingSpanMemory<Inaccessible>);
static_assert(!mkn::kul::FloatingSpanMemory<LocalInaccessible>);
// the host's steps by default where it accesses the memory; otherwise steps that do not compile
//  once used (static_assert), the layout's to be given
static_assert(std::is_base_of_v<mkn::kul::FloatingSpanHostOps<>,
                                mkn::kul::floating_span_ops<std::uint32_t, CountedMemory>>);
static_assert(!std::is_base_of_v<mkn::kul::FloatingSpanHostOps<>,
                                 mkn::kul::floating_span_ops<std::uint32_t, Inaccessible>>);
// one value in or out on the host: local memory only (none faulted over)
template <typename L>
concept inserts = requires(L l, typename L::Moves slides) {
  l.insert(0, slides);
  l.remove(0, 0);
};
static_assert(inserts<Layout>);
static_assert(!inserts<mkn::kul::FloatingSpanLayout<std::uint32_t, CountedMemory>>);

TEST(FloatingSpanLayout, memory_type) {
  using L = mkn::kul::FloatingSpanLayout<std::uint32_t, CountedMemory>;
  static_assert(std::is_same_v<L::Moves, std::vector<L::Move, Counted<L::Move>>>);
  auto const before = Counted<std::uint32_t>::allocations;
  L l(3);
  EXPECT_GT(Counted<std::uint32_t>::allocations, before);  // the per span arrays
  l.expect(1, 4);
  L::Moves slides;
  EXPECT_FALSE(l.reserve(slides));
  auto const moves = l.layout();  // a Counted vector of moves
  EXPECT_TRUE(moves.empty());
  EXPECT_EQ(l.capacity(), 4u);
  EXPECT_EQ(l.claim(1), 0u);
}

TEST(FloatingSpanLayout, memory_steps_given) {
  CountedOps::reserves = CountedOps::layouts = 0;  // static: --gtest_repeat
  mkn::kul::FloatingSpanLayout<std::uint32_t, Inaccessible, CountedOps> l(3);
  l.expect(1, 4);
  decltype(l)::Moves slides;
  EXPECT_FALSE(l.reserve(slides));
  std::ignore = l.layout();
  EXPECT_EQ(CountedOps::reserves, 1u);  // the steps given
  EXPECT_EQ(CountedOps::layouts, 1u);
  EXPECT_EQ(l.capacity(), 4u);
}

// nothing expected: a reserve places nothing, standing reservations as they are; resize empties
TEST(FloatingSpanLayout, nothing_expected_and_resize) {
  Layout l(3);
  l.expect(0, 2);
  std::ignore = l.layout();
  Moves slides;
  EXPECT_TRUE(l.reserve(slides));
  EXPECT_TRUE(slides.empty());
  EXPECT_EQ(l.tail_room(0), 2u);  // stands
  l.resize(5);
  EXPECT_EQ(l.spans(), 5u);
  EXPECT_EQ(l.capacity(), 0u);
  for (std::size_t k = 0; k < l.spans(); ++k)
    EXPECT_EQ(l.start(k) + l.size(k) + l.head_room(k) + l.tail_room(k), 0u);
  l.expect(4, 1);
  EXPECT_FALSE(l.reserve(slides));  // expected again: no block, short
}

// steps given: a reserve another's work does (a kernel of the owner's): nothing here
struct ReservedElsewhere : mkn::kul::FloatingSpanHostOps<> {
  template <typename Moves>
  static bool reserve(mkn::kul::FloatingSpanState<>& /*state*/, Moves& /*slides*/) {
    return true;
  }
};

TEST(FloatingSpanLayout, ops_given) {
  mkn::kul::FloatingSpanLayout<std::uint32_t, mkn::kul::HostMemory, ReservedElsewhere> l(2);
  l.expect(0, 3);
  decltype(l)::Moves slides;
  EXPECT_TRUE(l.reserve(slides));  // nothing reserved: the host's would have said short
  EXPECT_EQ(l.tail_room(0), 0u);
  EXPECT_TRUE(l.layout().empty());  // the host's: no values to move
  EXPECT_EQ(l.capacity(), 3u);
  EXPECT_EQ(l.tail_room(0), 3u);
}

// steps queued on a stream (an instance's), what they return waited on: as an async device's
struct Queued : mkn::kul::FloatingSpanHostOps<> {
  using Host = mkn::kul::FloatingSpanHostOps<>;
  struct Event {
    std::vector<std::function<void()>>* stream;
    void wait() const {
      for (auto const& step : *stream) step();
      stream->clear();
    }
  };
  std::vector<std::function<void()>> stream;
  int id = 0;

  template <typename Moves>
  Event reserve(mkn::kul::FloatingSpanState<>& state, Moves& slides) {
    stream.emplace_back([=, &slides]() mutable { Host::reserve(state, slides); });
    return {&stream};
  }
  template <typename Moves>
  Event layout(mkn::kul::FloatingSpanState<>& state, std::uint32_t const* gaps, Moves& moves) {
    stream.emplace_back([=, &moves]() mutable { Host::layout(state, gaps, moves); });
    return {&stream};
  }
};

TEST(FloatingSpanLayout, ops_queued) {
  Queued ops;
  ops.id = 3;
  mkn::kul::FloatingSpanLayout<std::uint32_t, mkn::kul::HostMemory, Queued> l(2, std::move(ops));
  EXPECT_EQ(l.ops().id, 3);  // the instance given, held
  l.expect(1, 5);
  decltype(l)::Moves moves;
  Queued::Event const done = l.layout(moves);  // what the ops return: to wait on
  EXPECT_EQ(l.capacity(), 0u);                 // queued, not run
  EXPECT_EQ(l.tail_room(1), 0u);
  done.wait();
  EXPECT_EQ(l.capacity(), 5u);
  EXPECT_EQ(l.tail_room(1), 5u);
  EXPECT_TRUE(moves.empty());
}

// reservations not claimed before another reserve: still the span's, no slot given twice
TEST(FloatingSpanLayout, reservations_stand) {
  Layout l(2);
  std::vector<std::uint32_t> const gaps{2, 0};
  EXPECT_TRUE(l.layout(gaps.data()).empty());
  Moves slides;
  l.expect(0, 1);
  ASSERT_TRUE(l.reserve(slides));
  l.expect(1, 1);
  ASSERT_TRUE(l.reserve(slides));
  EXPECT_NE(l.claim(0), l.claim(1));
  l.expect(0, 1);  // the block full: no room, kept for the layout, its tail room after
  EXPECT_FALSE(l.reserve(slides));
  std::ignore = l.layout();
  EXPECT_EQ(l.tail_room(0) + l.head_room(0), 1u);
}

TEST(FloatingSpanLayout, past_size) {
  EXPECT_EQ(mkn::kul::split_arrivals(3, 2147483646, 1), (std::array<std::size_t, 2>{3, 0}));
  mkn::kul::FloatingSpanLayout<std::uint8_t> l(3);
  l.expect(0, 200);
  EXPECT_THROW(l.expect(0, 200), std::length_error);  // would wrap to 144
  l.expect(1, 100);
  l.expect(2, 1);
  EXPECT_THROW(std::ignore = l.layout(), std::length_error);  // 301 slots: starts past 255
  EXPECT_EQ(l.capacity(), 0u);                                // unchanged
  EXPECT_EQ(l.start(2), 0u);
}

// the review's cases: flags of other types than bool; a resize that throws; arrivals expected
//  past what a counter of them would hold
struct IntFlags {
  template <typename T>
  using allocator = std::allocator<T>;
  static constexpr int local = 0;
  static constexpr int accessible = 1;
};
static_assert(mkn::kul::FloatingSpanMemory<IntFlags>);
static_assert(std::is_base_of_v<mkn::kul::FloatingSpanHostOps<>,
                                mkn::kul::floating_span_ops<std::uint32_t, IntFlags>>);

template <typename T>
struct Failing : std::allocator<T> {
  static inline std::size_t left = 1000;  // allocations before one throws
  Failing() = default;
  template <typename U>
  Failing(Failing<U> const&) {}
  template <typename U>
  struct rebind {
    using other = Failing<U>;
  };
  T* allocate(std::size_t const n) {
    if (left == 0) throw std::bad_alloc{};
    --left;
    return std::allocator<T>::allocate(n);
  }
};
struct FailingMemory : mkn::kul::HostMemory {
  template <typename T>
  using allocator = Failing<T>;
};

TEST(FloatingSpanLayout, resize_throws) {
  mkn::kul::FloatingSpanLayout<std::uint32_t, FailingMemory> l(1);
  l.expect(0, 2);
  std::ignore = l.layout();
  Failing<std::uint32_t>::left = 2;  // the third array's allocation throws
  EXPECT_THROW(l.resize(2), std::bad_alloc);
  Failing<std::uint32_t>::left = 1000;
  EXPECT_EQ(l.spans(), 1u);  // as it was
  EXPECT_EQ(l.capacity(), 2u);
  EXPECT_EQ(l.tail_room(0), 2u);
}

TEST(FloatingSpanLayout, expected_past_a_count) {
  mkn::kul::FloatingSpanLayout<std::size_t> l(2);
  l.expect(0, (std::numeric_limits<std::size_t>::max)());
  l.expect(1, 1);  // a total would wrap to 0: nothing expected
  decltype(l)::Moves slides;
  EXPECT_FALSE(l.reserve(slides));  // short: no block
}

TEST(FloatingSpanLayout, spread_by_weight) {
  std::array<double, 5> weights{3, 1, 1, 1, 3};
  std::array<std::uint32_t, 5> gaps{};
  mkn::kul::spread_by_weight(
      mkn::kul::WeightedSpread<>{.total = 10, .weights = weights, .gaps = gaps});
  // running totals 3.33 4.44 5.56 6.67 10, rounded: 3 4 6 7 10
  EXPECT_EQ(gaps, (std::array<std::uint32_t, 5>{3, 1, 2, 1, 3}));
  gaps.fill(0);
  mkn::kul::spread_by_weight(10u, weights, gaps);  // the parameter set made on the fly
  EXPECT_EQ(gaps, (std::array<std::uint32_t, 5>{3, 1, 2, 1, 3}));
  weights.fill(0);
  mkn::kul::spread_by_weight(10u, weights, gaps);
  EXPECT_EQ(gaps, (std::array<std::uint32_t, 5>{}));  // no weight: none
}

TEST(FloatingSpanLayout, carry_out) {
  std::vector<int> column{0, 1, 2, -1, 3, 4, -1};
  // slides as a reserve gives them: the furthest first, each a value along one slot
  mkn::kul::carry_out(std::vector<Move>{{5, 6, 1}, {4, 5, 1}, {2, 3, 1}}, column);
  EXPECT_EQ(column, (std::vector<int>{0, 1, 2, 2, 3, 3, 4}));
  std::vector<int> overlapping{0, 1, 2, 3, -1, -1};
  mkn::kul::carry_out(std::vector<Move>{{0, 2, 4}}, overlapping);  // up, overlapping
  EXPECT_EQ(overlapping, (std::vector<int>{0, 1, 0, 1, 2, 3}));
  mkn::kul::carry_out(std::vector<Move>{{2, 0, 4}}, overlapping);  // down, overlapping
  EXPECT_EQ(overlapping, (std::vector<int>{0, 1, 2, 3, 2, 3}));
}

// in regions: each span centred in its region (its values, gaps and arrivals), arrivals split
//  within it, never a neighbour slid
TEST(FloatingSpanLayout, regions) {
  Block b;
  auto l = filled(b, {2, 0, 2}, {2, 4, 2}, Placement::regions);
  EXPECT_EQ(l.capacity(), 12u);
  EXPECT_EQ(l.region(0), 0u);
  EXPECT_EQ(l.region(1), 4u);
  EXPECT_EQ(l.region(2), 8u);
  EXPECT_EQ(l.region(3), 12u);
  EXPECT_EQ(l.start(0), 1u);  // (4 - 2) / 2 into its region
  EXPECT_EQ(l.start(1), 6u);
  EXPECT_EQ(l.start(2), 9u);
  b.check(l);
  Moves slides;
  l.expect(0, 2);
  l.expect(1, 3);
  ASSERT_TRUE(l.reserve(slides));
  EXPECT_TRUE(slides.empty());
  EXPECT_EQ(l.head_room(0), 1u);  // 1 free before, 1 after
  EXPECT_EQ(l.tail_room(0), 1u);
  EXPECT_EQ(l.head_room(1) + l.tail_room(1), 3u);
  l.expect(2, 3);  // its region has 2 free: short, the others' reservations stand
  EXPECT_FALSE(l.reserve(slides));
  EXPECT_TRUE(slides.empty());
  auto const moves = l.layout();  // room for every reservation and arrival
  b.layout(moves, l.capacity());
  EXPECT_EQ(l.head_room(0) + l.tail_room(0), 2u);
  EXPECT_EQ(l.head_room(1) + l.tail_room(1), 3u);
  EXPECT_EQ(l.head_room(2) + l.tail_room(2), 3u);
  b.check(l);
}

TEST(FloatingSpanLayout, regions_not_laid) {
  Layout l(2, {}, Placement::regions);
  l.expect(0, 1);
  Moves slides;
  EXPECT_FALSE(l.reserve(slides));  // no regions yet: lay out
  EXPECT_FALSE(l.regions_laid());
  std::ignore = l.layout();
  EXPECT_TRUE(l.regions_laid());
  EXPECT_EQ(l.head_room(0) + l.tail_room(0), 1u);
}

// the review's cases: weights whose product with the total, or sum, overflows; a fold that throws
//  part way through changes nothing
TEST(FloatingSpanLayout, spread_huge_weights) {
  std::array<std::uint32_t, 2> gaps{};
  std::array<double, 1> one{1e308};
  mkn::kul::spread_by_weight(10u, one, std::span{gaps}.first<1>());
  EXPECT_EQ(gaps[0], 10u);
  std::array<double, 2> two{1e308, 1e308};
  mkn::kul::spread_by_weight(10u, two, gaps);
  EXPECT_EQ(gaps, (std::array<std::uint32_t, 2>{5, 5}));
}

TEST(FloatingSpanLayout, fold_throws_unchanged) {
  mkn::kul::FloatingSpanLayout<std::uint8_t> l(2, {}, Placement::regions);
  l.expect(0, 1);
  l.expect(1, 1);
  std::ignore = l.layout();  // a reservation in each, unclaimed
  l.expect(0, 1);
  l.expect(1, 255);  // 255 + its reservation: past uint8_t
  decltype(l)::Moves slides;
  EXPECT_THROW(std::ignore = l.reserve(slides), std::length_error);
  EXPECT_EQ(l.state().arrivals[0], 1u);  // as they were
  EXPECT_EQ(l.head_room(0) + l.tail_room(0), 1u);
  EXPECT_EQ(l.head_room(1) + l.tail_room(1), 1u);
  EXPECT_THROW(std::ignore = l.reserve(slides), std::length_error);  // again: no double count
  EXPECT_EQ(l.state().arrivals[0], 1u);
}

// a Size_t as wide as std::size_t: a reservation unclaimed and as many arrivals as expect takes,
//  their sum past Size_t though it would wrap std::size_t. The reserve and the layout throw, the
//  layout as it was
TEST(FloatingSpanLayout, past_size_t_as_wide_as_size_t) {
  auto constexpr most = (std::numeric_limits<std::uint64_t>::max)();
  for (auto const placement : {Placement::packed, Placement::regions}) {
    mkn::kul::FloatingSpanLayout<std::uint64_t> l(1, {}, placement);
    l.expect(0, 1);
    std::ignore = l.layout();
    l.expect(0, most);
    auto const capacity = l.capacity();
    decltype(l)::Moves slides;
    EXPECT_THROW(std::ignore = l.reserve(slides), std::length_error);
    EXPECT_THROW(std::ignore = l.layout(), std::length_error);
    EXPECT_EQ(l.state().arrivals[0], most);
    EXPECT_EQ(l.head_room(0) + l.tail_room(0), 1u);
    EXPECT_EQ(l.capacity(), capacity);
  }
}

TEST(FloatingSpanLayout, add_past) {
  std::size_t sum = 3;
  EXPECT_FALSE(mkn::kul::add_past(sum, 4, 7));
  EXPECT_EQ(sum, 7u);
  EXPECT_TRUE(mkn::kul::add_past(sum, 1, 7));
  EXPECT_EQ(sum, 7u);  // as it was
  constexpr auto most = (std::numeric_limits<std::size_t>::max)();
  sum = most;
  EXPECT_TRUE(mkn::kul::add_past(sum, 1, most));  // no wrap
  EXPECT_EQ(sum, most);
}

TEST(FloatingSpanLayout, insert_either_side) {
  Block b;
  auto l = filled(b, {2, 2, 2}, {1, 0, 2});  // [0 0 _][1 1][2 2 _ _]
  ASSERT_TRUE(b.insert(l, 0));               // its room after
  EXPECT_EQ(l.start(0), 0u);
  EXPECT_EQ(l.size(0), 3u);
  ASSERT_TRUE(b.insert(l, 1));  // none: span 2 slid along (its first after its last)
  EXPECT_EQ(l.size(1), 3u);
  EXPECT_EQ(l.start(2), 6u);
  ASSERT_TRUE(b.insert(l, 2));
  EXPECT_FALSE(b.insert(l, 2));  // the block full
  b.check(l);
}

TEST(FloatingSpanLayout, insert_slides_back) {
  Block b;
  auto l = filled(b, {2, 2, 2}, {1, 0, 0});  // [0 0 _][1 1][2 2]: span 2 has no room
  ASSERT_TRUE(b.insert(l, 2));               // span 1 slid back (its last before its first)
  EXPECT_EQ(l.start(1), 2u);
  EXPECT_EQ(l.start(2), 4u);
  EXPECT_EQ(l.size(2), 3u);
  b.check(l);
}

TEST(FloatingSpanLayout, insert_keeps_reservations) {
  Block b;
  auto l = filled(b, {2, 2}, {1, 1});  // [0 0 _][1 1 _]
  l.expect(0, 1);
  Moves slides;
  ASSERT_TRUE(l.reserve(slides));
  ASSERT_EQ(l.tail_room(0), 1u);  // span 0's free slot reserved
  ASSERT_TRUE(b.insert(l, 0));    // span 1 slid along for it
  EXPECT_EQ(l.tail_room(0), 1u);
  b.slots[l.claim(0)] = 0;
  EXPECT_EQ(l.size(0), 4u);
  b.check(l);
}

TEST(FloatingSpanLayout, insert_empty_span) {
  Block b;
  auto l = filled(b, {2, 0, 2}, {0, 4, 0});  // [0 0][_ _ _ _][2 2]
  ASSERT_TRUE(b.insert(l, 1));               // its old place, free
  EXPECT_EQ(l.start(1), 2u);
  for (std::size_t i = l.start(1); i < l.start(1) + l.size(1); ++i) b.slots[i] = -1;
  l.clear(1);
  ASSERT_TRUE(b.insert(l, 0));  // span 0 into span 1's old place
  ASSERT_TRUE(b.insert(l, 1));  // the room's middle: [3, 6)
  EXPECT_EQ(l.start(1), 4u);
  b.check(l);
}

TEST(FloatingSpanLayout, insert_in_regions) {
  Block b;
  auto l = filled(b, {2, 2}, {0, 2}, Placement::regions);  // regions [0, 2) [2, 6)
  EXPECT_FALSE(b.insert(l, 0));                            // its region full, nothing slid
  ASSERT_TRUE(b.insert(l, 1));
  ASSERT_TRUE(b.insert(l, 1));
  EXPECT_FALSE(b.insert(l, 1));
  EXPECT_EQ(l.region(1), l.start(1));
  b.check(l);
}

TEST(FloatingSpanLayout, remove_from_either_end) {
  Block b;
  auto l = filled(b, {3, 3}, {2, 0});  // [0 0 0 _ _][1 1 1]
  b.remove(l, 0, 0);  // more room after than before: it shrinks at its start, slot 0 its first
  EXPECT_EQ(l.start(0), 1u);
  EXPECT_EQ(l.size(0), 2u);
  b.remove(l, 1, 7);  // none after, two before: it shrinks at its end, slot 7 its last
  EXPECT_EQ(l.start(1), 5u);
  EXPECT_EQ(l.size(1), 2u);
  EXPECT_EQ(l.remove(1, 5), (Move{6, 5, 1}));  // its last into the hole
  b.slots[5] = b.slots[6];
  b.slots[6] = -1;
  EXPECT_EQ(l.size(1), 1u);
  b.check(l);
}

TEST(FloatingSpanLayout, resizeToAsManyZeroesInPlace) {  // nothing allocated
  for (auto const placement : {Placement::packed, Placement::regions}) {
    Layout l(3, {}, placement);
    l.expect(1, 2);
    auto const v = l.view();
    v.starts[1] = 2, v.sizes[1] = 1, v.head[1] = 1, v.tail[2] = 1;
    l.adopt(5);
    auto const* const starts = l.view().starts;
    l.resize(3);
    auto const w = l.view();
    EXPECT_EQ(w.starts, starts);
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_EQ(w.starts[k] + w.sizes[k] + w.head[k] + w.tail[k] + l.state().arrivals[k], 0u);
      if (placement == Placement::regions) {
        EXPECT_EQ(l.region(k), 0u);
      }
    }
    EXPECT_EQ(l.capacity(), 0u);
    EXPECT_FALSE(l.regions_laid());
    l.resize(4);  // more: new arrays
    EXPECT_EQ(l.spans(), 4u);
    EXPECT_EQ(l.size(3), 0u);
  }
}

TEST(FloatingSpanLayout, adopt) {
  for (auto const placement : {Placement::packed, Placement::regions}) {
    Block b;
    Layout l(3, {}, placement);
    l.expect(0, 1);
    b.slots = {0, 0, -1, 2, -1, -1};  // laid out by the owner: [0 0 _][2] then free
    auto const v = l.view();
    v.starts[0] = 0, v.sizes[0] = 2, v.starts[1] = 3, v.sizes[1] = 0, v.starts[2] = 3;
    v.sizes[2] = 1, v.tail[0] = 1;  // span 0's free slot reserved
    l.adopt(b.slots.size());
    EXPECT_EQ(l.tail_room(0), 1u);
    b.slots[l.claim(0)] = 0;
    EXPECT_EQ(l.capacity(), 6u);
    EXPECT_EQ(l.values(), 4u);
    auto const& c = l;
    EXPECT_EQ(c.starts()[2], 3u);
    EXPECT_EQ(c.sizes()[0], 3u);
    EXPECT_EQ(l.state().arrivals[0], 0u);  // nothing expected
    b.check(l);
    l.expect(2, 2);
    Moves slides;
    bool const fits = l.reserve(slides);
    EXPECT_EQ(fits, placement == Placement::packed);  // in regions: none laid yet
    if (!fits) {
      auto const moves = l.layout();  // capacity() after it
      b.layout(moves, l.capacity());
    }
    b.slots[l.claim(2)] = 2;
    b.slots[l.claim(2)] = 2;
    EXPECT_EQ(l.size(2), 3u);
    b.check(l);
  }
  mkn::kul::FloatingSpanLayout<std::uint8_t> l(1);  // past Size_t whatever std::size_t's width
  EXPECT_THROW(l.adopt(std::size_t{(std::numeric_limits<std::uint8_t>::max)()} + 1),
               std::length_error);
  EXPECT_EQ(l.capacity(), 0u);
}

TEST(FloatingSpanLayout, insert_adopted_in_regions) {  // no regions laid: the room the view has
  for (std::size_t const capacity : {1u, 2u}) {
    Layout l(1, {}, Placement::regions);
    auto const v = l.view();
    v.starts[0] = 0, v.sizes[0] = 1;
    l.adopt(capacity);
    Moves slides;
    auto const slot = l.insert(0, slides);
    EXPECT_TRUE(slides.empty());
    if (capacity == 1) {  // full
      EXPECT_FALSE(slot);
      EXPECT_EQ(l.size(0), 1u);
      continue;
    }
    ASSERT_TRUE(slot);
    EXPECT_EQ(*slot, 1u);
    EXPECT_EQ(l.size(0), 2u);
    EXPECT_EQ(l.remove(0, 0), (Move{1, 0, 1}));  // its last into the hole
    EXPECT_EQ(l.size(0), 1u);
  }
}
