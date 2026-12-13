

#include "test_common.hpp"

#include "mkn/kul/span.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

TEST(Span, init) {
  {
    std::vector<double> v{1, 2, 3};
    mkn::kul::Span<double> span0{v};
    double i = 1;
    for (auto const& d0 : span0) EXPECT_EQ(d0, i++);

    mkn::kul::Span<double> span1{span0};
    i = 1;
    for (auto const& d0 : span1) EXPECT_EQ(d0, i++);
  }
  std::vector<double> const v{1, 2, 3};
  mkn::kul::Span<double const> span{v};
  double i = 1;
  for (auto const& d0 : span) EXPECT_EQ(d0, i++);
}

TEST(owned_span_set, carvesOneAllocation) {
  auto set =
      mkn::kul::owned_span_set<double>(std::vector<double>(6), std::vector<std::size_t>{1, 2, 3});
  EXPECT_EQ(set->spans(), 3u);
  EXPECT_EQ(set->size(), 6u);
  EXPECT_EQ((*set)[1].data(), (*set)[0].data() + 1);  // one block, in turn
  EXPECT_EQ((*set)[2].data(), (*set)[0].data() + 3);

  double v = 0;
  for (auto span : *set)
    for (auto& d : span) d = v++;  // 0 | 1 2 | 3 4 5
  std::vector<std::vector<double>> const expected{{0}, {1, 2}, {3, 4, 5}};
  for (std::size_t i = 0; i < expected.size(); i++)
    EXPECT_EQ(std::vector<double>((*set)[i].begin(), (*set)[i].end()), expected[i]) << i;
}

TEST(owned_span_set, emptySpans) {
  auto set =
      mkn::kul::owned_span_set<double>(std::vector<double>(3), std::vector<std::size_t>{2, 0, 1});
  auto it = set->begin();
  EXPECT_EQ((*it).size(), 2u);
  EXPECT_EQ((*++it).size(), 0u);  // empty span in the middle
  EXPECT_EQ((*++it).size(), 1u);
  EXPECT_TRUE(++it == set->end());

  auto const none =
      mkn::kul::owned_span_set<double>(std::vector<double>{}, std::vector<std::size_t>{});
  EXPECT_TRUE(none->begin() == none->end());
}

TEST(owned_span_set, refusesSizesPastTheOwner) {
  EXPECT_THROW(
      mkn::kul::owned_span_set<double>(std::vector<double>(2), std::vector<std::size_t>{1, 2}),
      std::out_of_range);
}

TEST(SpanSet, spansAnywhereInMemory) {
  std::vector<double> a{1, 2}, b{3, 4, 5};  // two allocations
  mkn::kul::SpanSet<double> set{{mkn::kul::Span<double>{a}, mkn::kul::Span<double>{b}}};
  EXPECT_EQ(set.spans(), 2u);
  EXPECT_EQ(set.size(), 5u);
  set[1][0] = 30;  // a view: writes reach the memory it spans
  EXPECT_EQ(b[0], 30);

  std::vector<double> c{6};
  set.push_back(mkn::kul::Span<double>{c});
  EXPECT_EQ(set.size(), 6u);
  std::vector<double> seen;
  for (auto const& span : set) seen.insert(seen.end(), span.begin(), span.end());
  EXPECT_EQ(seen, (std::vector<double>{1, 2, 30, 4, 5, 6}));
}

TEST(owned_span, ownsAnAllocation) {
  auto span = mkn::kul::owned_span<double>(std::vector<double>(3, 2.));
  EXPECT_EQ(span->size(), 3u);
  for (auto const& v : *span) EXPECT_EQ(v, 2.);
  auto const copy = span;  // shared: the values live while any copy does
  span.reset();
  EXPECT_EQ((*copy)[2], 2.);
}

TEST(owned_span, viewsMemoryOwnedElsewhere) {
  // a handle on memory something else owns (e.g. a python array): no copy of the values
  struct Handle {
    std::shared_ptr<std::vector<double>> keep;
    double* data() { return keep->data(); }
    [[nodiscard]] std::size_t size() const { return keep->size(); }
  };
  auto values = std::make_shared<std::vector<double>>(std::vector<double>{1, 2});
  auto span = mkn::kul::owned_span<double>(Handle{values});
  EXPECT_EQ(span->data(), values->data());
  values.reset();  // the handle keeps them
  EXPECT_EQ((*span)[1], 2.);
}

TEST(owned_span, constValues) {
  auto const span = mkn::kul::owned_span<double const>(std::vector<double>(2, 3.));
  static_assert(std::is_same_v<decltype(span->data()), double const*>);
  EXPECT_EQ((*span)[1], 3.);

  struct ReadOnly {  // memory only read through the handle
    std::shared_ptr<std::vector<double> const> keep;
    double const* data() const { return keep->data(); }
    [[nodiscard]] std::size_t size() const { return keep->size(); }
  };
  auto const ro = mkn::kul::owned_span<double const>(
      ReadOnly{std::make_shared<std::vector<double> const>(std::vector<double>{4, 5})});
  EXPECT_EQ((*ro)[1], 5.);
}

TEST(owned_span_set, constValues) {
  auto const set = mkn::kul::owned_span_set<double const>(std::vector<double>{0, 1, 2},
                                                          std::vector<std::size_t>{1, 2});
  static_assert(std::is_same_v<decltype((*set)[0].data()), double const*>);
  EXPECT_EQ(set->size(), 3u);
  EXPECT_EQ((*set)[1][1], 2.);
}

TEST(to_span, keepsConst) {
  std::vector<double> v{1, 2};
  mkn::kul::Span<double const> const cs{v};
  auto const s = mkn::kul::to_span(cs);
  static_assert(std::is_same_v<decltype(s), mkn::kul::Span<double const> const>);
  EXPECT_EQ(s[1], 2.);
  auto const m = mkn::kul::to_span(v);
  static_assert(std::is_same_v<decltype(m), mkn::kul::Span<double> const>);
}

TEST(SpanSet, pushBackOfItsOwnSpan) {
  std::vector<double> a{1, 2};
  mkn::kul::SpanSet<double> set{{mkn::kul::Span<double>{a}}};
  for (int i = 0; i < 64; ++i) set.push_back(*set.begin());  // reallocations on the way
  EXPECT_EQ(set.spans(), 65u);
  EXPECT_EQ(set.size(), 130u);
}

TEST(owned_span_set, exactFitAndEmptySpans) {
  auto set =
      mkn::kul::owned_span_set<double>(std::vector<double>(3), std::vector<std::size_t>{0, 3, 0});
  EXPECT_EQ(set->spans(), 3u);
  EXPECT_EQ(set->size(), 3u);
}

TEST(Span, setters) {
  std::vector<double> a{1, 2, 3}, b{4, 5};
  mkn::kul::Span<double> span{a};
  span.set_size(2);
  EXPECT_EQ(span.size(), 2u);
  EXPECT_EQ(span.end(), a.data() + 2);
  span.set_data(b.data());
  EXPECT_EQ(span[1], 5.);
  *span.size_address() = 1;  // as an atomic update would
  EXPECT_EQ(span.size(), 1u);

  span = {a.data() + 1, 2};  // both at once
  EXPECT_EQ(span.data(), a.data() + 1);
  EXPECT_EQ(span.size(), 2u);
  EXPECT_EQ(span[1], 3.);
}

namespace {
// 2 fields, of 2 then 1 patches, of tiles {2, 3}, {1} then {4}: leaves 2 3 1 4
auto layout_3(std::size_t const align = 1) {
  using Layout = mkn::kul::NestedSpanLayout<3>;
  return std::make_shared<Layout const>(
      std::array<std::vector<std::size_t>, 2>{std::vector<std::size_t>{2, 1},
                                              std::vector<std::size_t>{2, 1, 1}},
      std::vector<std::size_t>{2, 3, 1, 4}, align);
}
}  // namespace

TEST(NestedSpanLayout, nodesSpanTheirLeaves) {
  auto const layout = layout_3();
  EXPECT_EQ(layout->size(), 10u);
  EXPECT_EQ(layout->nodes(0), 2u);
  EXPECT_EQ(layout->nodes(1), 3u);
  EXPECT_EQ(layout->nodes(2), 4u);
  EXPECT_EQ(layout->children(0, 1), (std::pair<std::size_t, std::size_t>{2, 3}));
  EXPECT_EQ(layout->children(1, 0), (std::pair<std::size_t, std::size_t>{0, 2}));
  EXPECT_EQ(layout->offset(0, 0), 0u);  // field 0: leaves 0 1 2
  EXPECT_EQ(layout->size(0, 0), 6u);
  EXPECT_EQ(layout->offset(0, 1), 6u);  // field 1: leaf 3
  EXPECT_EQ(layout->size(0, 1), 4u);
  EXPECT_EQ(layout->offset(1, 1), 5u);  // field 0's second patch: leaf 2
  EXPECT_EQ(layout->size(1, 1), 1u);
}

TEST(NestedSpanLayout, alignedLeavesLeaveGapsInTheirNodes) {
  auto const layout = layout_3(4);
  EXPECT_EQ(layout->offset(2, 1), 4u);
  EXPECT_EQ(layout->offset(2, 2), 8u);
  EXPECT_EQ(layout->offset(2, 3), 12u);
  EXPECT_EQ(layout->size(1, 0), 7u);  // leaves 0 and 1: 2, a gap of 2, 3
  EXPECT_EQ(layout->size(), 16u);     // the last leaf's end, no trailing gap
}

TEST(NestedSpanLayout, emptyNodes) {
  using Layout = mkn::kul::NestedSpanLayout<2>;
  Layout const layout{{std::vector<std::size_t>{1, 0, 2}}, std::vector<std::size_t>{3, 1, 2}};
  EXPECT_EQ(layout.size(1, 0), 0u + 3u);
  EXPECT_EQ(layout.size(0, 1), 0u);
  EXPECT_EQ(layout.offset(0, 1), 3u);  // where its leaves would be
  EXPECT_EQ(layout.offset(0, 2), 3u);
  EXPECT_EQ(layout.size(0, 2), 3u);
}

TEST(NestedSpanLayout, refusesAFanoutNotCoveringTheLevelBelow) {
  using Layout = mkn::kul::NestedSpanLayout<2>;
  EXPECT_THROW((Layout{{std::vector<std::size_t>{1, 1}}, std::vector<std::size_t>{1, 2, 3}}),
               std::invalid_argument);
  EXPECT_THROW((Layout{{std::vector<std::size_t>{3}}, std::vector<std::size_t>{1, 2, 3}, 0}),
               std::invalid_argument);
}

TEST(NestedSpanSet, spansDownAPath) {
  std::vector<double> block(10);
  mkn::kul::NestedSpanSet<double, 3> const set{block.data(), layout_3()};
  EXPECT_EQ(set.at(1).data(), block.data() + 6);
  EXPECT_EQ(set.at(0, 1).data(), block.data() + 5);  // field 0, its second patch
  EXPECT_EQ(set.at(0, 0, 1).data(), block.data() + 2);
  EXPECT_EQ(set.at(0, 0, 1).size(), 3u);
  EXPECT_EQ(set.at(1, 0, 0).data(), block.data() + 6);
  EXPECT_EQ(set.span(2, 3).data(), set.at(1, 0, 0).data());

  std::vector<double> other(10);  // the same layout over another block
  EXPECT_EQ(set.over(other.data()).at(0, 1).data(), other.data() + 5);
}

TEST(NestedSpanLeaves, triviallyCopyableOverOneBlockOrABlockPerGroup) {
  static_assert(std::is_trivially_copyable_v<mkn::kul::NestedSpanLeaves<double>>);
  std::vector<double> block(10);
  mkn::kul::NestedSpanSet<double, 3> const set{block.data(), layout_3()};
  auto const leaves = set.leaves();
  ASSERT_EQ(leaves.size(), 4u);
  for (std::size_t i = 0; i < leaves.size(); i++) {
    EXPECT_EQ(leaves[i].data(), set.span(2, i).data());
    EXPECT_EQ(leaves[i].size(), set.span(2, i).size());
  }

  // a block per group (e.g. per tile arrays): leaves 0..2 in the first, 3 in the second
  std::vector<double> tile0(6), tile1(4);
  std::array<double*, 2> const bases{tile0.data(), tile1.data()};
  std::vector<std::size_t> const groups{0, 0, 0, 1}, offsets{0, 2, 5, 0};
  mkn::kul::NestedSpanLeaves<double> const grouped{nullptr,        bases.data(), groups.data(),
                                                   offsets.data(), leaves.sizes, 4};
  EXPECT_EQ(grouped[2].data(), tile0.data() + 5);
  EXPECT_EQ(grouped[3].data(), tile1.data());
  EXPECT_EQ(grouped[3].size(), 4u);

  // the same over byte columns of 8 byte items
  std::array<std::byte*, 2> const byte_bases{reinterpret_cast<std::byte*>(tile0.data()),
                                             reinterpret_cast<std::byte*>(tile1.data())};
  mkn::kul::NestedSpanLeaves<std::byte> const as_bytes{
      nullptr, byte_bases.data(), groups.data(), offsets.data(), leaves.sizes, 4, 8};
  EXPECT_EQ(as_bytes[2].data(), reinterpret_cast<std::byte*>(tile0.data() + 5));
  EXPECT_EQ(as_bytes[1].size(), 3u * 8u);

  // narrow metadata: 40 items of 8 bytes is 320, past std::uint8_t
  std::vector<std::byte> wide(400);
  std::array<std::uint8_t, 1> const at{10}, n{40};
  mkn::kul::NestedSpanLeaves<std::byte, std::uint8_t> const narrow{
      wide.data(), nullptr, nullptr, at.data(), n.data(), 1, 8};
  EXPECT_EQ(narrow[0].data(), wide.data() + 80);
  EXPECT_EQ(narrow[0].size(), 320u);
}

TEST(owned_nested_span_set, ownsOrViews) {
  auto const set = mkn::kul::owned_nested_span_set<double>(std::vector<double>(12), layout_3());
  EXPECT_EQ(set->size(), 10u);  // the owner's two spare values past the layout
  for (auto& d : set->at(0)) d = 1;
  EXPECT_EQ(set->at(0, 1)[0], 1);

  std::vector<double> elsewhere(10);
  auto const view =
      mkn::kul::owned_nested_span_set<double>(mkn::kul::Span<double>{elsewhere}, layout_3());
  EXPECT_EQ(view->data(), elsewhere.data());

  EXPECT_THROW(mkn::kul::owned_nested_span_set<double>(std::vector<double>(9), layout_3()),
               std::out_of_range);
}

TEST(NestedSpanLayout, refusesOffsetsPastSize) {
  using Layout = mkn::kul::NestedSpanLayout<1, std::uint8_t>;
  EXPECT_THROW((Layout{{}, std::vector<std::uint8_t>{200, 100}}), std::overflow_error);
  EXPECT_THROW((Layout{{}, std::vector<std::uint8_t>{250, 1}, 8}), std::overflow_error);  // pad
  EXPECT_EQ((Layout{{}, std::vector<std::uint8_t>{200, 55}}.size()), 255u);               // fits
}

TEST(NestedSpanLayout, refusesAFanoutCountPastTheLevelBelow) {
  using Layout = mkn::kul::NestedSpanLayout<2>;
  EXPECT_THROW((Layout{{std::vector<std::size_t>{SIZE_MAX, 2}}, std::vector<std::size_t>{1}}),
               std::invalid_argument);
}

template <typename S>
concept has_as_const = requires(S s) { mkn::kul::as_const(s); };

TEST(Span, as_const) {
  std::vector<double> v(4);
  mkn::kul::Span<double> const s{v};
  auto const c = mkn::kul::as_const(s);
  static_assert(std::is_same_v<decltype(c), mkn::kul::Span<double const> const>);
  EXPECT_EQ(c.data(), v.data());
  EXPECT_EQ(c.size(), 4u);
  static_assert(has_as_const<mkn::kul::Span<double>>);
  static_assert(!has_as_const<mkn::kul::Span<double const>>);  // read only already
}

TEST(Span, overlap) {
  std::vector<double> v(10), w(4);
  mkn::kul::Span<double> const a{v.data(), 4}, b{v.data() + 3, 4}, c{v.data() + 4, 6};
  EXPECT_TRUE(mkn::kul::overlap(a, b));  // one value shared
  EXPECT_TRUE(mkn::kul::overlap(b, a));
  EXPECT_FALSE(mkn::kul::overlap(a, c));                          // adjacent: none
  EXPECT_FALSE(mkn::kul::overlap(a, mkn::kul::Span<double>{w}));  // another allocation
  EXPECT_FALSE(mkn::kul::overlap(a, mkn::kul::Span<double>{v.data() + 1, 0}));       // empty
  EXPECT_TRUE(mkn::kul::overlap(a, mkn::kul::Span<double const>{v.data() + 2, 1}));  // const
}
