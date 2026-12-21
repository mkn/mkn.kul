// fields read only while an enum has a value (dao::when), and options with modes (dao::OneOf)

#include "gtest/gtest.h"
#include "mkn/kul/dao.hpp"
#include "mkn/kul/dao/one_of.hpp"
#include "mkn/kul/dao/yaml.hpp"
#include "yaml-cpp/yaml.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>

namespace {
namespace dao = mkn::kul::dao;
enum class Refinement : std::uint8_t { boxes, tagging };
enum class Closure : std::uint8_t { isothermal, polytropic };
}  // namespace

template <>
struct mkn::kul::dao::names<Refinement> {
  static constexpr std::string_view of[] = {"boxes", "tagging"};
};
template <>
struct mkn::kul::dao::names<Closure> {
  static constexpr std::string_view of[] = {"isothermal", "polytropic"};
};

namespace {

struct Tagging {
  double threshold = .1;
  static auto fields(auto& self) { return std::tuple{dao::kv{"threshold", self.threshold}}; }
};
struct Boxes {
  int levels = 0;
  static auto fields(auto& self) { return std::tuple{dao::kv{"levels", self.levels}}; }
};
struct Amr {
  Refinement refinement = Refinement::boxes;
  Tagging tagging;
  Boxes boxes;
  static auto fields(auto& self) {
    return std::tuple{
        dao::kv{"refinement", self.refinement},
        dao::kv{"tagging", self.tagging, dao::when{self.refinement, Refinement::tagging}},
        dao::kv{"boxes", self.boxes, dao::when{self.refinement, Refinement::boxes, dao::required}}};
  }
};
struct Misordered {  // a when before its enum
  Tagging tagging;
  Refinement refinement = Refinement::boxes;
  static auto fields(auto& self) {
    return std::tuple{
        dao::kv{"tagging", self.tagging, dao::when{self.refinement, Refinement::tagging}},
        dao::kv{"refinement", self.refinement}};
  }
};

struct Outer {  // a when on an earlier field's member, not a field: refused
  struct Inner {
    Refinement refinement = Refinement::boxes;  // shares Inner's address
    static auto fields(auto& self) { return std::tuple{dao::kv{"refinement", self.refinement}}; }
  } inner;
  Tagging tagging;
  static auto fields(auto& self) {
    return std::tuple{
        dao::kv{"inner", self.inner},
        dao::kv{"tagging", self.tagging, dao::when{self.inner.refinement, Refinement::tagging}}};
  }
};

struct Isothermal {
  double Te = 0;
  static auto fields(auto& self) { return std::tuple{dao::kv{"Te", self.Te, dao::required}}; }
};
struct Polytropic {
  double gamma = 5. / 3, K = 1;
  static auto fields(auto& self) {
    return std::tuple{dao::kv{"gamma", self.gamma}, dao::kv{"K", self.K}};
  }
};
using Electrons = dao::OneOf<Closure, Isothermal, Polytropic>;
struct Model {
  Electrons electrons = Electrons::of<Closure::isothermal>();
  static auto fields(auto& self) {
    return std::tuple{dao::kv{"electrons", self.electrons, dao::required}};
  }
};

struct Named {  // a field named as the mode key
  std::string mode;
  static auto fields(auto& self) { return std::tuple{dao::kv{"mode", self.mode}}; }
};
struct Clashing {
  dao::OneOf<Closure, Named, Polytropic> electrons;
  static auto fields(auto& self) { return std::tuple{dao::kv{"electrons", self.electrons}}; }
};

struct Unique {  // moved, never copied
  int n = 1;
  Unique() = default;
  Unique(Unique const&) = delete;
  Unique(Unique&&) = default;
  Unique& operator=(Unique const&) = delete;
  Unique& operator=(Unique&&) = default;
  static auto fields(auto& self) { return std::tuple{dao::kv{"n", self.n}}; }
};
struct Uniques {
  dao::OneOf<Closure, Unique, Polytropic> electrons;
  static auto fields(auto& self) { return std::tuple{dao::kv{"electrons", self.electrons}}; }
};

struct Wrapped {
  std::optional<Electrons> optional;
  std::variant<double, Electrons> variant;
  static auto fields(auto& self) {
    return std::tuple{dao::kv{"optional", self.optional}, dao::kv{"variant", self.variant}};
  }
};

template <typename D>
std::string error(std::string const& yaml) {
  try {
    dao::read<D>(YAML::Load(yaml), "in");
  } catch (dao::Exception const& e) {
    return e.what();
  }
  return "";
}
bool has(std::string const& s, std::string const& part) {
  return s.find(part) != std::string::npos;
}

}  // namespace

TEST(DaoYamlWhen, readWhileActive) {
  auto const amr =
      dao::read<Amr>(YAML::Load("refinement: tagging\ntagging: {threshold: .3}"), "in");
  EXPECT_EQ(amr.refinement, Refinement::tagging);
  EXPECT_EQ(amr.tagging.threshold, .3);
  EXPECT_EQ(amr.boxes.levels, 0);  // inactive: its defaults
  // active, optional: its defaults when not given
  EXPECT_EQ(dao::read<Amr>(YAML::Load("refinement: tagging"), "in").tagging.threshold, .1);
  EXPECT_EQ(dao::read<Amr>(YAML::Load("boxes: {levels: 2}"), "in").boxes.levels, 2);
}

TEST(DaoYamlWhen, refusedWhileInactive) {
  EXPECT_TRUE(has(error<Amr>("boxes: {levels: 1}\ntagging: {threshold: .3}"),
                  "in.tagging: only with refinement: tagging"));
  EXPECT_TRUE(has(error<Amr>("refinement: tagging\nboxes: {levels: 1}"),
                  "in.boxes: only with refinement: boxes"));
  EXPECT_TRUE(has(error<Amr>("refinement: boxes"), "in.boxes: required"));  // required, active
  EXPECT_TRUE(has(error<Misordered>("refinement: tagging"),
                  "in.tagging: its when's enum is not a field before it"));
  EXPECT_TRUE(has(error<Outer>("inner: {refinement: tagging}"),
                  "in.tagging: its when's enum is not a field before it"));
}

TEST(DaoYamlOneOf, modes) {
  auto const iso = dao::read<Model>(YAML::Load("electrons: {mode: isothermal, Te: .2}"), "in");
  EXPECT_EQ(iso.electrons.mode, Closure::isothermal);
  EXPECT_EQ(iso.electrons.get<Closure::isothermal>().Te, .2);

  auto const poly = dao::read<Model>(YAML::Load("electrons: {mode: polytropic, K: 2}"), "in");
  EXPECT_EQ(poly.electrons.name(), "polytropic");
  EXPECT_EQ(poly.electrons.get<Closure::polytropic>().K, 2);
  EXPECT_EQ(poly.electrons.get<Closure::polytropic>().gamma, 5. / 3);

  // a mode's DAO held already: its values the defaults
  Model held;
  held.electrons.set<Closure::polytropic>({.gamma = 2});
  dao::read(YAML::Load("electrons: {mode: polytropic, K: 3}"), held, "in");
  EXPECT_EQ(held.electrons.get<Closure::polytropic>().gamma, 2);
  EXPECT_EQ(held.electrons.get<Closure::polytropic>().K, 3);

  // another mode held as well: the one read made active
  held.electrons.set<Closure::isothermal>({.Te = .1}).set<Closure::polytropic>();
  dao::read(YAML::Load("electrons: {mode: isothermal, Te: .3}"), held, "in");
  EXPECT_EQ(held.electrons.mode, Closure::isothermal);
  EXPECT_EQ(held.electrons.name(), "isothermal");
  EXPECT_EQ(held.electrons.get<Closure::isothermal>().Te, .3);

  // held in an optional or a variant: the same
  Wrapped wrapped;
  wrapped.optional = Electrons::of<Closure::polytropic>({.gamma = 2});
  wrapped.variant = Electrons::of<Closure::polytropic>({.gamma = 3});
  dao::read(YAML::Load("optional: {mode: polytropic, K: 4}\nvariant: {mode: polytropic, K: 5}"),
            wrapped, "in");
  EXPECT_EQ(wrapped.optional->get<Closure::polytropic>().gamma, 2);
  EXPECT_EQ(wrapped.optional->get<Closure::polytropic>().K, 4);
  EXPECT_EQ(std::get<Electrons>(wrapped.variant).get<Closure::polytropic>().gamma, 3);
  EXPECT_EQ(std::get<Electrons>(wrapped.variant).get<Closure::polytropic>().K, 5);
}

TEST(DaoYamlOneOf, movedNotCopied) {
  auto read = dao::read<Uniques>(YAML::Load("electrons: {mode: isothermal, n: 2}"), "in");
  EXPECT_EQ(read.electrons.get<Closure::isothermal>().n, 2);
  read.electrons.get<Closure::isothermal>().n = 3;  // held: its values the defaults
  dao::read(YAML::Load("electrons: {mode: isothermal}"), read, "in");
  EXPECT_EQ(read.electrons.get<Closure::isothermal>().n, 3);
}

TEST(DaoYamlOneOf, errorsNameWhere) {
  EXPECT_TRUE(has(error<Model>("electrons: {Te: 1}"), "in.electrons.mode: required"));
  EXPECT_TRUE(has(error<Model>("electrons: {mode: adiabatic}"),
                  "adiabatic is not one of isothermal, polytropic"));
  EXPECT_TRUE(has(error<Model>("electrons: {mode: isothermal}"), "in.electrons.Te: required"));
  EXPECT_TRUE(has(error<Model>("electrons: {mode: isothermal, Te: 1, gamma: 2}"),
                  "unexpected key gamma"));  // another mode's field
  EXPECT_TRUE(has(error<Model>("electrons: isothermal"), "in.electrons: a map expected"));
  EXPECT_TRUE(has(error<Clashing>("electrons: {mode: isothermal}"),
                  "in.electrons.mode: the name of its OneOf's mode key"));
}
