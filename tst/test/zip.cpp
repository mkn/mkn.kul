

#include "test_common.hpp"

#include "mkn/kul/zip.hpp"

#include <array>
#include <memory>
#include <tuple>
#include <vector>
#include <numeric>
#include <iterator>
#include <algorithm>
#include <type_traits>

TEST(ZipOperations, works) {
  auto d0f = []() {
    return std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};  //   45
  };
  std::vector<double> const d1{10, 11, 12, 13, 14, 15, 16, 17, 18, 19};             //  145
  std::array<double, 10> const d2{0, 100, 200, 300, 400, 500, 600, 700, 800, 900};  // 4500 = 4690

  auto d0 = d0f();
  EXPECT_EQ(d0.size(), d1.size());
  EXPECT_EQ(d1.size(), d2.size());

  double result = 0;
  for (auto const& [a, b, c] : mkn::kul::zip_range(d0f(), d1, d2)) result += a + b + c;
  EXPECT_EQ(result, 4690);

  double expected = 0;
  for (auto const& v : d0) expected += v;
  for (auto const& v : d1) expected += v;
  for (auto const& v : d2) expected += v;

  EXPECT_EQ(result, expected);

  double acc = 0;
  acc += std::accumulate(d0.begin(), d0.end(), 0.0);
  acc += std::accumulate(d1.begin(), d1.end(), 0.0);
  acc += std::accumulate(d2.begin(), d2.end(), 0.0);
  EXPECT_EQ(result, acc);
}

namespace {
// columns: a key, and a value carried with it
struct Columns {
  std::vector<int> key{5, 3, 9, 1, 7, 3};
  std::vector<double> val{50, 30, 90, 10, 70, 31};
  auto begin() {
    return mkn::kul::zip::make_zip_iterator(mkn::kul::zip::make_tuple(key.data(), val.data()));
  }
  auto end() { return begin() + static_cast<std::ptrdiff_t>(key.size()); }
};
using It = decltype(std::declval<Columns&>().begin());
static_assert(std::random_access_iterator<It>);
static_assert(std::permutable<It>);
// as trivially copyable as a std::tuple of its columns (libstdc++ and libc++'s: kernels
//  capture it, MSVC's copy is not trivial)
static_assert(std::is_trivially_copy_constructible_v<It> ==
              std::is_trivially_copy_constructible_v<std::tuple<int*, double*>>);
static_assert(std::is_trivially_destructible_v<It>);
}  // namespace

TEST(ZipIterator, reads_and_writes) {
  Columns c;
  auto it = c.begin();
  auto [k, v] = it[2];
  EXPECT_EQ(k, 9);
  EXPECT_EQ(v, 90);
  k = 4, v = 40;  // through the references
  EXPECT_EQ(c.key[2], 4);
  EXPECT_EQ(c.val[2], 40);
  *(it + 1) = std::tuple<int, double>{2, 20};
  EXPECT_EQ(mkn::kul::zip::get<0>(*(it + 1)), 2);
  EXPECT_EQ(c.val[1], 20);
  it[0] = it[5];  // elements copied, not references
  EXPECT_EQ(c.key[0], 3);
  EXPECT_EQ(c.val[0], 31);
  EXPECT_EQ(c.end() - c.begin(), 6);
  EXPECT_TRUE(c.begin() < c.end());
}

TEST(ZipIterator, sorts) {
  {
    Columns c;
    std::sort(c.begin(), c.end(),
              [](auto const& a, auto const& b) { return get<0>(a) < get<0>(b); });
    EXPECT_EQ(c.key, (std::vector<int>{1, 3, 3, 5, 7, 9}));
    for (std::size_t i = 0; i < c.key.size(); ++i)
      EXPECT_EQ(static_cast<int>(c.val[i]) / 10, c.key[i]);
  }
  {
    Columns c;
    std::ranges::stable_sort(c.begin(), c.end(), {}, [](auto const& e) { return get<0>(e); });
    EXPECT_EQ(c.key, (std::vector<int>{1, 3, 3, 5, 7, 9}));
    EXPECT_EQ(c.val, (std::vector<double>{10, 30, 31, 50, 70, 90}));
  }
}

TEST(ZipIterator, partitions) {
  Columns c;
  auto const odd = [](auto const& e) { return get<0>(e) > 4; };
  auto const mid = std::partition(c.begin(), c.end(), odd);
  EXPECT_EQ(mid - c.begin(), 3);
  for (auto it = c.begin(); it != c.end(); ++it) {
    EXPECT_EQ(odd(*it), it < mid);
    EXPECT_EQ(static_cast<int>(get<1>(*it)) / 10, get<0>(*it));
  }
  Columns d;
  auto const sub = std::ranges::partition(d.begin(), d.end(), odd);
  EXPECT_EQ(sub.begin() - d.begin(), 3);
}

TEST(ZipIterator, const_and_mutable) {
  Columns c;
  auto const* k = c.key.data();
  auto const* v = c.val.data();
  auto const cb = mkn::kul::zip::make_zip_iterator(k, v);  // over T const*
  auto const ce = cb + 6;
  // a mutable iterator converts, compares and subtracts with a const one
  decltype(cb) from_mutable = c.begin() + 2;
  EXPECT_EQ(from_mutable, cb + 2);
  EXPECT_TRUE(c.begin() == cb);
  EXPECT_TRUE(cb < c.end());
  EXPECT_EQ(ce - c.begin(), 6);
  EXPECT_EQ(c.end() - cb, 6);
  // a const element's values written through a mutable one
  c.begin()[0] = cb[3];
  EXPECT_EQ(c.key[0], 1);
  EXPECT_EQ(c.val[0], 10);
  std::tuple<int, double> const held = cb[2];
  EXPECT_EQ(get<0>(held), 9);
  static_assert(!std::is_assignable_v<decltype(cb[0]), std::tuple<int, double>>);
  using CIt = std::remove_const_t<decltype(cb)>;
  static_assert(std::random_access_iterator<CIt>);
  static_assert(!std::indirectly_writable<CIt, std::tuple<int, double>>);
  static_assert(!std::is_swappable_v<decltype(cb[0])>);
  static_assert(!std::indirectly_swappable<CIt>);
  EXPECT_EQ(std::find_if(cb, ce, [](auto const& e) { return get<0>(e) == 7; }) - cb, 4);
}

TEST(ZipIterator, move_only) {
  std::array<std::unique_ptr<int>, 3> ptrs{std::make_unique<int>(2), std::make_unique<int>(0),
                                           std::make_unique<int>(1)};
  std::array<int, 3> keys{2, 0, 1};
  auto const b = mkn::kul::zip::make_zip_iterator(ptrs.data(), keys.data());
  b[0] = std::tuple<std::unique_ptr<int>, int>{std::make_unique<int>(5), 5};  // moved in
  EXPECT_EQ(*ptrs[0], 5);
  std::ranges::swap(b[0], b[2]);  // swapped
  EXPECT_EQ(*ptrs[2], 5);
  EXPECT_EQ(keys[2], 5);
  EXPECT_EQ(*ptrs[0], 1);
  EXPECT_EQ(keys[0], 1);
}
