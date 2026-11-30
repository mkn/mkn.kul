

#include "test_common.hpp"

#include "mkn/kul/span.hpp"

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
  auto set = mkn::kul::owned_span_set<double>(std::vector<double>(6), std::vector<size_t>{1, 2, 3});
  EXPECT_EQ(set->spans(), 3u);
  EXPECT_EQ(set->size(), 6u);
  EXPECT_EQ((*set)[1].data(), (*set)[0].data() + 1);  // one block, in turn
  EXPECT_EQ((*set)[2].data(), (*set)[0].data() + 3);

  double v = 0;
  for (auto span : *set)
    for (auto& d : span) d = v++;  // 0 | 1 2 | 3 4 5
  std::vector<std::vector<double>> const expected{{0}, {1, 2}, {3, 4, 5}};
  for (size_t i = 0; i < expected.size(); i++)
    EXPECT_EQ(std::vector<double>((*set)[i].begin(), (*set)[i].end()), expected[i]) << i;
}

TEST(owned_span_set, emptySpans) {
  auto set = mkn::kul::owned_span_set<double>(std::vector<double>(3), std::vector<size_t>{2, 0, 1});
  auto it = set->begin();
  EXPECT_EQ((*it).size(), 2u);
  EXPECT_EQ((*++it).size(), 0u);  // empty span in the middle
  EXPECT_EQ((*++it).size(), 1u);
  EXPECT_TRUE(++it == set->end());

  auto const none = mkn::kul::owned_span_set<double>(std::vector<double>{}, std::vector<size_t>{});
  EXPECT_TRUE(none->begin() == none->end());
}

TEST(owned_span_set, refusesSizesPastTheOwner) {
  EXPECT_THROW(mkn::kul::owned_span_set<double>(std::vector<double>(2), std::vector<size_t>{1, 2}),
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
    size_t size() const { return keep->size(); }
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
    size_t size() const { return keep->size(); }
  };
  auto const ro = mkn::kul::owned_span<double const>(
      ReadOnly{std::make_shared<std::vector<double> const>(std::vector<double>{4, 5})});
  EXPECT_EQ((*ro)[1], 5.);
}

TEST(owned_span_set, constValues) {
  auto const set = mkn::kul::owned_span_set<double const>(std::vector<double>{0, 1, 2},
                                                          std::vector<size_t>{1, 2});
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
  auto set = mkn::kul::owned_span_set<double>(std::vector<double>(3), std::vector<size_t>{0, 3, 0});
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
