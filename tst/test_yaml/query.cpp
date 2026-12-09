#include "gtest/gtest.h"

#include "mkn/kul/generator.hpp"
#include "mkn/kul/yaml.hpp"
#include "mkn/kul/yaml/query.hpp"
#include "yaml-cpp/yaml.h"

#include <functional>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <string>
#include <variant>
#include <vector>

namespace {
namespace yaml = mkn::kul::yaml;

YAML::Node const doc = YAML::Load(R"(
name: proj
property:
  mkn.kul.version: master
profile:
- name: base
  inc: base_inc
- name: lib
  parent: base
  inc: |
    inc
    ext
  arg: -O2 "-DX=a b"
- name: test
  parent: lib
  inc: [t_inc, inc]
  test: test.cpp
- name: loop_a
  parent: loop_b
- name: loop_b
  parent: loop_a
- name: lost
  parent: nowhere
)");

std::vector<std::string> names(mkn::kul::Generator<YAML::Node> nodes) {
  std::vector<std::string> out;
  for (auto const& n : nodes) out.push_back(n["name"].Scalar());
  return out;
}

template <typename T>
std::vector<std::string> values(std::vector<T> const& found) {
  std::vector<std::string> out;
  for (auto const& f : found) out.push_back(f.value);
  return out;
}
}  // namespace

TEST(YamlQuery, chainFollowsLinks) {
  EXPECT_EQ(names(yaml::chain(doc["profile"], "test")),
            (std::vector<std::string>{"test", "lib", "base"}));
  EXPECT_TRUE(names(yaml::chain(doc["profile"], "")).empty());
}

TEST(YamlQuery, chainOverNodes) {  // e.g. a file's root and its profiles
  std::vector<YAML::Node> nodes{doc};
  for (auto const& n : doc["profile"]) nodes.push_back(n);
  auto const link = [](YAML::Node const& n) {
    return n["name"].Scalar() == "proj" ? std::string{"test"}
           : n["parent"]                ? n["parent"].Scalar()
                                        : std::string{};
  };
  EXPECT_EQ(names(yaml::chain(nodes, "proj", "name", link)),
            (std::vector<std::string>{"proj", "test", "lib", "base"}));
}

TEST(YamlQuery, chainOverAGenerator) {  // single pass: base is before lib, the search for lib
  //  passes it, the search for base must find it still
  EXPECT_EQ(names(yaml::chain(yaml::query(doc, "profile.*"), "test")),
            (std::vector<std::string>{"test", "lib", "base"}));
  auto const link = [](YAML::Node const& n) {
    return n["parent"] ? n["parent"].Scalar() : std::string{};
  };
  EXPECT_EQ(names(yaml::chain(yaml::query(doc, "profile.*"), "lib", "name", link)),
            (std::vector<std::string>{"lib", "base"}));
}

TEST(YamlQuery, chainThrowsOnCycleAndMissing) {
  EXPECT_THROW(names(yaml::chain(doc["profile"], "loop_a")), yaml::Exception);
  EXPECT_THROW(names(yaml::chain(doc["profile"], "lost")), yaml::Exception);
  EXPECT_THROW(names(yaml::chain(doc["profile"], "none")), yaml::Exception);
}

TEST(YamlQuery, chainLinkCallable) {  // e.g. a parent: the caller resolves first
  auto const link = [](YAML::Node const& n) {
    return n["parent"] && n["parent"].Scalar() != "base" ? n["parent"].Scalar() : std::string{};
  };
  EXPECT_EQ(names(yaml::chain(doc["profile"], "test", "name", link)),
            (std::vector<std::string>{"test", "lib"}));
}

TEST(YamlQuery, linesUnique) {
  auto const incs =
      yaml::chain(doc["profile"], "test") | yaml::Extract{"inc"} | yaml::Lines{} | yaml::Unique{};
  EXPECT_EQ(values(incs), (std::vector<std::string>{"t_inc", "inc", "ext", "base_inc"}));
}

TEST(YamlQuery, firstStopsTheWalk) {
  auto const test = yaml::chain(doc["profile"], "test") | yaml::Extract{"test"} | yaml::First{};
  ASSERT_TRUE(test);
  EXPECT_EQ(test->value.Scalar(), "test.cpp");
  // lost's parent is missing: first stops at lost itself, the walk never reaches the throw
  EXPECT_FALSE((yaml::chain(doc["profile"], "lost") | yaml::Extract{"name"} | yaml::First{})
                   ->value.Scalar()
                   .empty());
}

TEST(YamlQuery, args) {
  auto const args = yaml::chain(doc["profile"], "test") | yaml::Extract{"arg"} | yaml::Lines{} |
                    yaml::Args{} | yaml::Collect{};
  EXPECT_EQ(values(args), (std::vector<std::string>{"-O2", "-DX=a b"}));
}

TEST(YamlQuery, origin) {
  struct Where {
    std::string file;
  };
  auto const found = yaml::chain(doc["profile"], "lib") | yaml::From<Where>{{"mkn.yaml"}} |
                     yaml::Extract{"inc"} | yaml::Collect{};
  ASSERT_EQ(found.size(), 2u);
  EXPECT_EQ(found[0].origin.file, "mkn.yaml");
}

TEST(YamlQuery, paths) {
  EXPECT_EQ(names(yaml::query(doc, "profile[name=test]")), (std::vector<std::string>{"test"}));
  EXPECT_EQ(names(yaml::query(doc, "profile[1]")), (std::vector<std::string>{"lib"}));
  EXPECT_EQ((yaml::query(doc, "profile[name=test].test") | yaml::Collect{}).at(0).Scalar(),
            "test.cpp");
  EXPECT_EQ((yaml::query(doc, R"(property.mkn\.kul\.version)") | yaml::Collect{}).at(0).Scalar(),
            "master");
  EXPECT_EQ((yaml::query(doc, "profile.*.name") | yaml::Collect{}).size(), 6u);
  EXPECT_TRUE((yaml::query(doc, "profile[name=none].inc") | yaml::Collect{}).empty());
  EXPECT_TRUE((yaml::query(doc, "profile[9]") | yaml::Collect{}).empty());
}

TEST(YamlQuery, entriesWhen) {  // e.g. maiken's if_inc: the entries for this OS
  auto const doc = YAML::Load(R"(
profile:
- name: a
  parent: b
  if_inc: {nix: "x\ny", win: w}
- name: b
  if_inc: {nix: z, bsd: q}
)");
  auto const nix = [](std::string const& key) { return key == "nix"; };
  auto const incs = yaml::chain(doc["profile"], "a") | yaml::Extract{"if_inc"} | yaml::Entries{} |
                    yaml::When{nix} | yaml::Values{} | yaml::Lines{} | yaml::Collect{};
  EXPECT_EQ(values(incs), (std::vector<std::string>{"x", "y", "z"}));

  auto const keys = yaml::chain(doc["profile"], "a") | yaml::Extract{"if_inc"} | yaml::Entries{} |
                    yaml::Collect{};
  ASSERT_EQ(keys.size(), 4u);
  EXPECT_EQ(keys[3].value.key, "bsd");
  EXPECT_TRUE(
      (yaml::chain(doc["profile"], "a") | yaml::Extract{"name"} | yaml::Entries{} | yaml::Collect{})
          .empty());  // a scalar has no entries
}

TEST(YamlQuery, chainOverAView) {  // a filter view: not const iterable
  std::vector<YAML::Node> all;
  for (auto const& n : doc["profile"]) all.push_back(n);
  auto profiles =
      all | std::views::filter([](YAML::Node const& n) { return n["name"].IsDefined(); });
  EXPECT_EQ(names(yaml::chain(profiles, "test")),
            (std::vector<std::string>{"test", "lib", "base"}));
}

TEST(YamlQuery, entriesUniqueAndStatefulWhen) {
  auto const settings = YAML::Load("{nix: a, win: b, bsd: c}");
  auto const entries =
      yaml::query(settings, "") | yaml::From<int>{} | yaml::Entries{} | yaml::Unique{};
  EXPECT_EQ(entries.size(), 3u);
  auto const first = yaml::query(settings, "") | yaml::From<int>{} | yaml::Entries{} |
                     yaml::When{[n = 0](std::string const&) mutable { return ++n == 1; }} |
                     yaml::Collect{};
  ASSERT_EQ(first.size(), 1u);
  EXPECT_EQ(first[0].value.key, "nix");
}

TEST(YamlQuery, escapedFilterKeys) {
  auto const doc = YAML::Load(R"(profile: [{"a=b": x, "a]b": y, name: z}])");
  EXPECT_EQ((yaml::query(doc, R"(profile[a\=b=x].name)") | yaml::Collect{}).size(), 1u);
  EXPECT_EQ((yaml::query(doc, R"(profile[a\]b=y].name)") | yaml::Collect{}).size(), 1u);
  EXPECT_TRUE((yaml::query(doc, R"(profile[a=b=x])") | yaml::Collect{}).empty());  // a: b=x
}

TEST(YamlQuery, pathErrors) {
  for (auto const* bad : {"profile[x", "profile]", "profile[]", "profile[a1]", "a\\",
                          "profile[99999999999999999999999]"})
    EXPECT_THROW(yaml::query(doc, bad) | yaml::Collect{}, yaml::Exception) << bad;
}

TEST(YamlQuery, noTreeWrites) {  // const access only: a missing key is not created
  YAML::Node copy = YAML::Clone(doc);
  auto const before = YAML::Dump(copy);
  (void)(yaml::query(copy, "profile[name=test].missing.deeper") | yaml::Collect{});
  (void)(yaml::chain(copy["profile"], "test") | yaml::Extract{"missing"} | yaml::Collect{});
  EXPECT_EQ(YAML::Dump(copy), before);
}
