
#include "test_common.hpp"

#include "mkn/kul/dao.hpp"
#include "mkn/kul/zip.hpp"
#include "mkn/kul/dao/columns.hpp"

#include <array>
#include <tuple>
#include <vector>
#include <cstddef>
#include <utility>
#include <iterator>
#include <algorithm>
#include <type_traits>

namespace {
namespace dao = mkn::kul::dao;

// a particle, written once: P<val> the struct, P<col> a row of columns
template <dao::Spec S = dao::val>
struct P {
  dao::of<S, double> weight;
  dao::of<S, std::array<int, 2>> cell;
  dao::of<S, std::array<double, 3>> v;

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"weight", self.weight}, dao::kv{"cell", self.cell},
                      dao::kv{"v", self.v}};
  }
};
static_assert(std::is_trivially_copyable_v<P<>>);
static_assert(std::is_same_v<decltype(P<dao::col>::weight), double&>);
static_assert(std::is_same_v<decltype(P<dao::ccol>::weight), double const&>);
static_assert(std::is_same_v<decltype(P<dao::col>::v), dao::ColumnArray<double, 3>>);

// 6 particles: weight i, cell {i, -i}, v {i, 10 i, 100 i}, stored in reverse
struct Columns {
  std::vector<double> w;
  std::array<std::vector<int>, 2> c;
  std::array<std::vector<double>, 3> v;
  Columns() {
    for (int i = 5; i >= 0; --i) {
      w.push_back(i);
      c[0].push_back(i), c[1].push_back(-i);
      v[0].push_back(i), v[1].push_back(10 * i), v[2].push_back(100 * i);
    }
  }
  auto begin() {
    return dao::rows<P>(
        {w.data(), {c[0].data(), c[1].data()}, {v[0].data(), v[1].data(), v[2].data()}});
  }
  auto end() { return begin() + static_cast<std::ptrdiff_t>(w.size()); }
  [[nodiscard]] auto begin() const {
    return dao::rows<P, dao::ccol>(
        {w.data(), {c[0].data(), c[1].data()}, {v[0].data(), v[1].data(), v[2].data()}});
  }
  void check_sorted() const {
    for (std::size_t i = 0; i < w.size(); ++i) {
      auto const e = static_cast<int>(i);
      EXPECT_EQ(w[i], e);
      EXPECT_EQ(c[0][i], e);
      EXPECT_EQ(c[1][i], -e);
      EXPECT_EQ(v[1][i], 10 * e);
      EXPECT_EQ(v[2][i], 100 * e);
    }
  }
};
using It = decltype(std::declval<Columns&>().begin());
using CIt = decltype(std::declval<Columns const&>().begin());
static_assert(std::random_access_iterator<It>);
static_assert(std::permutable<It>);
static_assert(std::is_same_v<std::iter_value_t<It>, P<>>);
// as trivially copyable as a std::tuple of its columns (libstdc++ and libc++'s: kernels
//  capture it, MSVC's copy is not trivial)
static_assert(std::is_trivially_copy_constructible_v<It> ==
              std::is_trivially_copy_constructible_v<
                  std::tuple<double*, std::array<int*, 2>, std::array<double*, 3>>>);
static_assert(std::random_access_iterator<CIt>);
static_assert(!std::indirectly_writable<CIt, P<>>);
static_assert(!std::indirectly_swappable<CIt>);
}  // namespace

TEST(DaoColumns, rows_read_and_write) {
  Columns cs;
  auto it = cs.begin();
  auto const r = it[1];  // particle 4
  EXPECT_EQ(r.weight, 4);
  EXPECT_EQ(r.cell[1], -4);
  EXPECT_EQ(r.v[2], 400);
  r.v[0] = 7;  // through the references
  EXPECT_EQ(cs.v[0][1], 7);
  P<> const p = it[0];  // a row's values
  EXPECT_EQ(p.v, (std::array<double, 3>{5, 50, 500}));
  it[2] = P<>{1.5, {8, 9}, {1, 2, 3}};
  EXPECT_EQ(cs.w[2], 1.5);
  EXPECT_EQ(cs.c[1][2], 9);
  EXPECT_EQ(cs.v[2][2], 3);
  it[3] = it[0];  // values, not references
  EXPECT_EQ(cs.v[1][3], 50);
  EXPECT_EQ(cs.end() - cs.begin(), 6);
}

TEST(DaoColumns, sorts_and_partitions) {
  {
    Columns cs;
    std::sort(cs.begin(), cs.end(),
              [](auto const& a, auto const& b) { return a.weight < b.weight; });
    cs.check_sorted();
  }
  {
    Columns cs;
    std::ranges::sort(cs.begin(), cs.end(), {}, [](auto const& p) { return p.cell[0]; });
    cs.check_sorted();
  }
  {
    Columns cs;
    auto const heavy = [](auto const& p) { return p.weight > 2; };
    auto const mid = std::partition(cs.begin(), cs.end(), heavy);
    EXPECT_EQ(mid - cs.begin(), 3);
    for (auto it = cs.begin(); it != cs.end(); ++it) {
      EXPECT_EQ(heavy(*it), it < mid);
      EXPECT_EQ((*it).v[1], 10 * (*it).weight);
    }
  }
}

TEST(DaoColumns, const_rows) {
  Columns cs;
  auto const cb = std::as_const(cs).begin();
  CIt const from_mutable = cs.begin() + 2;
  EXPECT_EQ(from_mutable, cb + 2);
  EXPECT_EQ(cs.end() - cb, 6);
  EXPECT_EQ(cb[2].weight, 3);
  cs.begin()[0] = cb[5];
  EXPECT_EQ(cs.w[0], 0);
  EXPECT_EQ(std::find_if(cb, cb + 6, [](auto const& p) { return p.cell[1] == -2; }) - cb, 3);
}
