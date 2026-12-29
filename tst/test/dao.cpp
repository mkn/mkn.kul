
#include "test_common.hpp"

#include "mkn/kul/dao.hpp"
#include "mkn/kul/lang/compiler.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {
using mkn::kul::lang::CompileDAO;
using mkn::kul::lang::CompileDAO_crt;
using mkn::kul::lang::CompileEnv;
using mkn::kul::lang::Mode;
namespace dao = mkn::kul::dao;

static_assert(std::is_aggregate_v<CompileDAO<>> and std::is_aggregate_v<CompileDAO_crt>);
static_assert(std::is_same_v<decltype(CompileDAO_crt::in), std::string const&>);
static_assert(std::is_same_v<decltype(CompileDAO_crt::args), std::vector<std::string> const&>);
static_assert(std::is_same_v<decltype(CompileDAO<dao::ref>::args), std::vector<std::string>&>);
static_assert(std::is_same_v<decltype(CompileDAO_crt::mode), Mode>);  // small: a value
static_assert(std::is_same_v<dao::string<dao::val>, std::string>);
static_assert(std::is_same_v<dao::list<dao::crt, int>, std::vector<int> const&>);
static_assert(dao::Moded<CompileDAO<>> and dao::Moded<CompileDAO_crt>);

// members may ignore the mode, and a DAO need not have modes
template <dao::Spec S = dao::val>
struct Fixed {
  template <dao::Spec O>
  using with = Fixed<O>;

  std::string const& name;  // a reference in every mode
  std::string tag = {};     // owned in every mode
  dao::string<S> in = {};

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name}, dao::kv{"tag", self.tag}, dao::kv{"in", self.in}};
  }
  template <dao::Spec O>
    requires(O.mode != dao::Mode::ref)
  operator Fixed<O>() const {
    return dao::as<O>(*this);
  }
};
static_assert(std::is_same_v<decltype(Fixed<>::name), std::string const&>);
static_assert(std::is_same_v<decltype(Fixed<dao::crt>::tag), std::string>);

struct Plain {
  std::string const& name;
  static auto fields(auto& self) { return std::tuple{dao::kv{"name", self.name}}; }
};
static_assert(dao::Dao<Plain> and not dao::Moded<Plain>);

std::string describe(CompileDAO_crt const dao) {
  std::string s = dao.compiler + " " + dao.in + " -o " + dao.out;
  for (auto const& a : dao.args) s += " " + a;
  return s;
}

void add_arg(CompileDAO<dao::ref> const dao) { dao.args.push_back("-DX"); }

template <typename T>
concept RefConvertible = requires(T t) { add_arg(t); };
}  // namespace

TEST(Dao, valueConvertsToViews) {
  CompileDAO<> job{.compiler = "g++", .in = "a.cpp", .out = "a.o", .args = {"-O2"}};
  EXPECT_EQ(describe(job), "g++ a.cpp -o a.o -O2");
  add_arg(job);  // a non const value gives a ref view
  EXPECT_EQ(describe(job), "g++ a.cpp -o a.o -O2 -DX");
  static_assert(not RefConvertible<CompileDAO<> const&>);
}

TEST(Dao, viewsFromBraces) {
  CompileEnv const env;
  std::string const c = "clang++", in = "b.cpp", out = "b.o";
  std::vector<std::string> const args{"-g"};
  EXPECT_EQ(describe({env, c, in, out, args}), "clang++ b.cpp -o b.o -g");
  EXPECT_EQ(describe({.env = env, .compiler = c, .in = in, .out = out, .args = args}),
            "clang++ b.cpp -o b.o -g");
}

TEST(Dao, viewCopiesToValue) {
  CompileEnv const env;
  std::string const c = "cc", in = "c.c", out = "c.o";
  std::vector<std::string> const args{"-O3"};
  CompileDAO<> job = CompileDAO_crt{env, c, in, out, args, Mode::SHAR, true};
  EXPECT_EQ(job.args, args);
  EXPECT_EQ(job.mode, Mode::SHAR);
  EXPECT_TRUE(job.dryRun);
  EXPECT_NE(&job.args, &args);  // owned
}

TEST(Dao, fixedMembers) {
  std::string const name = "lib";
  Fixed<> const f{name, "t", "a.cpp"};
  Fixed<dao::crt> const v = f;
  EXPECT_EQ(&v.name, &name);
  EXPECT_EQ(&v.in, &f.in);
  EXPECT_EQ(v.tag, "t");
}

namespace {
struct Cut {
  int at = 0, size = 1;
};
int cut_end(Cut const& c) { return c.at + c.size; }
MKN_KUL_DAO_FN([[nodiscard]] int, cut_end, Cut)
}  // namespace

TEST(Dao, positionalOverload) {
  EXPECT_EQ(cut_end(2, 3), 5);
  EXPECT_EQ(cut_end(2), 3);
  EXPECT_EQ(cut_end(Cut{1, 1}), 2);
}

namespace {
// a DAO of DAOs: its leaves given flat, the nodes filled by brace elision
struct Extent {
  int at = 0, size = 1;
};
struct Placed {
  Extent x, y;
  int extra = 0;
};
int area(Placed const& p) { return p.x.size * p.y.size + p.extra; }
MKN_KUL_DAO_FN([[nodiscard]] int, area, Placed)

// decltype(auto): fn's reference returned as one
struct Element {
  std::vector<int>& values;
  int at = 0;
};
int& element(Element const& e) { return e.values[static_cast<std::size_t>(e.at)]; }
MKN_KUL_DAO_FN(decltype(auto), element, Element)

// a forwarding constructor filling a nested DAO flat
struct Region {
  Placed placed;
  explicit Region(Placed const& p) : placed{p} {}
  MKN_KUL_DAO_ELISION_BEGIN
  Region(auto&&... leaves)
    requires(sizeof...(leaves) > 1)
      : Region(Placed{std::forward<decltype(leaves)>(leaves)...}) {}
  MKN_KUL_DAO_ELISION_END
};
}  // namespace

TEST(Dao, nestedFilledFlat) {
  EXPECT_EQ(area(0, 2, 0, 3), 6);
  EXPECT_EQ(area(0, 2, 0, 3, 1), 7);
  EXPECT_EQ(area(Placed{{0, 2}, {0, 3}, 0}), 6);
  EXPECT_EQ(Region(0, 2, 0, 3).placed.y.size, 3);
}

TEST(Dao, referenceReturned) {
  std::vector<int> v{1, 2};
  element(v, 1) = 5;
  EXPECT_EQ(v[1], 5);
  static_assert(std::is_same_v<decltype(element(v, 0)), int&>);
}

namespace {
template <dao::Spec S = dao::val>
struct PlainMembers {  // members with no text in them: copied by resolve
  template <dao::Spec O>
  using with = PlainMembers<O>;

  std::vector<bool> flags = {};
  std::variant<int, std::reference_wrapper<int>> value = 0;
  dao::typed<S, int> n = dao::initial<S>(1);
  // an alternative settled, one copied (no default constructor)
  std::variant<dao::typed<S, int>, std::reference_wrapper<int>> mixed = dao::initial<S>(0);

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"flags", self.flags}, dao::kv{"value", self.value},
                      dao::kv{"n", self.n}, dao::kv{"mixed", self.mixed}};
  }
};
}  // namespace

TEST(Dao, resolveCopiesPlainMembers) {
  int i = 7;
  PlainMembers<dao::written> written{
      {true, false}, std::ref(i), dao::text<int>{"${n}", "x"}, std::ref(i)};
  auto const resolve = [](std::string const&) { return std::string{"3"}; };
  auto const resolved = dao::resolve(written, resolve);
  EXPECT_EQ(resolved.flags, (std::vector<bool>{true, false}));
  EXPECT_EQ(std::get<1>(resolved.value).get(), 7);
  EXPECT_EQ(resolved.n, 3);
  EXPECT_EQ(&std::get<1>(resolved.mixed).get(), &i);
  written.mixed = dao::text<int>{"${n}", "x"};
  EXPECT_EQ(std::get<0>(dao::resolve(written, resolve).mixed), 3);
}
