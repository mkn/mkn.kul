#include "gtest/gtest.h"

#include "mkn/kul/dao.hpp"
#include "mkn/kul/dao/yaml.hpp"
#include "yaml-cpp/yaml.h"

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

// a cut of maiken's project file as DAOs: the schema is fields()
namespace {
namespace dao = mkn::kul::dao;

enum class Mode { none, static_, shared };
}  // namespace

template <>
struct mkn::kul::dao::names<Mode> {
  static constexpr std::string_view of[] = {"none", "static", "shared"};
};

namespace {

struct Env {
  std::string name, value;
  std::optional<Mode> mode;

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name, dao::required},
                      dao::kv{"value", self.value, dao::required}, dao::kv{"mode", self.mode}};
  }
};

struct Dep {
  std::optional<std::string> name, local, version;
  std::vector<std::string> profile;

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name}, dao::kv{"local", self.local},
                      dao::kv{"version", self.version}, dao::kv{"profile", self.profile}};
  }
  static void check(Dep const& d, std::string const& where) {  // across fields
    if (!d.name && !d.local) KEXCEPT(dao::Exception, where + ": name or local");
  }
};

struct SrcPaths {
  std::vector<std::string> paths, files, skip;

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"paths", self.paths}, dao::kv{"files", self.files},
                      dao::kv{"skip", self.skip}};
  }
};

auto const if_key = [](auto const& entries, std::string const& where) {  // each key
  for (auto const& [key, value] : entries)
    if (key != "bin" && key != "lib" && key != "nix" && key != "win")
      KEXCEPT(dao::Exception, where + "." + key + ": not a condition");
};

struct Profile {
  std::string name;
  std::optional<std::string> parent, main;
  std::vector<std::string> inc, arg;
  std::variant<std::vector<std::string>, SrcPaths> src;
  std::optional<Mode> mode;
  dao::entries<std::string> if_arg;
  std::vector<Env> env;
  std::vector<Dep> dep;
  unsigned short threads = 1;
  bool install = false;
  double atol = 1e-13;
  std::optional<float> rtol;
  dao::text<unsigned short> jobs;  // may be a property: typed when resolved

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name, dao::required},
                      dao::kv{"parent", self.parent},
                      dao::kv{"main", self.main},
                      dao::kv{"inc", self.inc},
                      dao::kv{"arg", self.arg},
                      dao::kv{"src", self.src},
                      dao::kv{"mode", self.mode},
                      dao::kv{"if_arg", self.if_arg, dao::optional, if_key},
                      dao::kv{"env", self.env},
                      dao::kv{"dep", self.dep},
                      dao::kv{"threads", self.threads},
                      dao::kv{"install", self.install},
                      dao::kv{"atol", self.atol},
                      dao::kv{"rtol", self.rtol},
                      dao::kv{"jobs", self.jobs}};
  }
};

// one definition, as written (properties kept, read per file) and resolved (encoded, used)
template <dao::Spec S = dao::val>
struct Step {
  template <dao::Spec O>
  using with = Step<O>;

  std::string name;
  dao::typed<S, int> n = dao::initial<S>(1);

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name, dao::required}, dao::kv{"n", self.n}};
  }
};

template <dao::Spec S = dao::val>
struct Job {
  template <dao::Spec O>
  using with = Job<O>;

  std::string name;
  dao::typed<S, unsigned short> jobs = dao::initial<S, unsigned short>(1);
  dao::typed<S, double> atol = dao::initial<S>(1e-13);
  std::optional<dao::typed<S, Mode>> mode;
  std::vector<Step<S>> steps;
  dao::entries<dao::typed<S, double>> limits;
  Step<dao::written> fixed{};  // written in every mode: resolve resolves it too
  std::optional<dao::typed<S, int>> retries = dao::initial<S>(3);
  std::variant<dao::entries<int>, std::string> quota;

  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name, dao::required},
                      dao::kv{"jobs", self.jobs},
                      dao::kv{"atol", self.atol},
                      dao::kv{"mode", self.mode},
                      dao::kv{"steps", self.steps},
                      dao::kv{"limits", self.limits},
                      dao::kv{"fixed", self.fixed},
                      dao::kv{"retries", self.retries},
                      dao::kv{"quota", self.quota}};
  }
};
static_assert(std::is_same_v<decltype(Job<dao::written>::jobs), dao::text<unsigned short>>);
static_assert(std::is_same_v<decltype(Job<>::jobs), unsigned short>);

Profile read(std::string const& yaml) {
  return dao::read<Profile>(YAML::Load(yaml), "mkn.yaml:profile[0]");
}

std::string error(std::string const& yaml) {
  try {
    read(yaml);
  } catch (dao::Exception const& e) {
    return e.what();
  }
  return "";
}
}  // namespace

TEST(DaoYaml, reads) {
  auto const p = read(R"(
name: lib
parent: base
inc: |
  inc
  ext
arg: [-O2, -g]
src: src
mode: shared
if_arg:
  nix: -fPIC
  win: -DWIN
env:
- name: PATH
  value: /bin
  mode: none
dep:
- name: kul
  profile: [a, b]
- local: ../x
threads: 8
install: true
atol: 1e-14
rtol: -.inf
)");
  EXPECT_EQ(p.name, "lib");
  EXPECT_EQ(p.parent, "base");
  EXPECT_FALSE(p.main);
  EXPECT_EQ(p.inc, (std::vector<std::string>{"inc", "ext"}));  // a scalar's lines
  EXPECT_EQ(p.arg, (std::vector<std::string>{"-O2", "-g"}));
  EXPECT_EQ(std::get<0>(p.src), (std::vector<std::string>{"src"}));
  EXPECT_EQ(p.mode, Mode::shared);
  ASSERT_EQ(p.if_arg.size(), 2u);
  EXPECT_EQ(p.if_arg[1].first, "win");
  EXPECT_EQ(p.env.at(0).mode, Mode::none);
  EXPECT_EQ(p.dep.at(0).profile, (std::vector<std::string>{"a", "b"}));
  EXPECT_EQ(p.dep.at(1).local, "../x");
  EXPECT_EQ(p.threads, 8);
  EXPECT_TRUE(p.install);
  EXPECT_EQ(p.atol, 1e-14);
  EXPECT_EQ(p.rtol, -std::numeric_limits<float>::infinity());
  EXPECT_TRUE(std::isnan(read("name: x\natol: .nan").atol));
  EXPECT_EQ(read("name: x\natol: +2.5").atol, 2.5);
  EXPECT_EQ(read("name: x").atol, 1e-13);  // missing: the default
}

TEST(DaoYaml, textTypedWhenResolved) {
  auto const props = [](std::string const& raw) {  // the caller's resolver, e.g. maiken's
    return raw == "${n}" ? std::string{"6"} : raw == "${bad}" ? std::string{"x"} : raw;
  };
  auto const now = read("name: x\njobs: 4");
  ASSERT_TRUE(now.jobs.value);  // parsed at read
  EXPECT_EQ(now.jobs.get(props), 4);

  auto const later = read("name: x\njobs: ${n}");
  EXPECT_FALSE(later.jobs.value);  // a property: kept as written
  EXPECT_EQ(later.jobs.raw, "${n}");
  EXPECT_EQ(later.jobs.get(props), 6);

  auto const bad = read("name: x\njobs: ${bad}");
  try {
    (void)bad.jobs.get(props);
    FAIL();
  } catch (dao::Exception const& e) {  // after resolving, still naming where it was written
    EXPECT_NE(std::string{e.what()}.find("mkn.yaml:profile[0].jobs: not a number in range: x"),
              std::string::npos)
        << e.what();
  }
}

TEST(DaoYaml, writtenThenResolved) {
  auto const props = [](std::string const& raw) {
    if (raw == "${n}") return std::string{"6"};
    if (raw == "${mode}") return std::string{"static"};
    if (raw == "${tol}") return std::string{"1e-9"};
    return raw;
  };
  auto const written = dao::read<Job<dao::written>>(YAML::Load(R"(
name: build
jobs: ${n}
mode: ${mode}
steps:
- {name: a, n: 2}
- {name: b, n: '${n}'}  # ${...} in flow style is quoted
- {name: c}
limits:
  cpu: ${tol}
  mem: 0.5
fixed:
  name: f
  n: ${n}
quota: {cpu: 2}
)"),
                                                    "job.yaml");
  EXPECT_FALSE(written.jobs.value);  // a property: kept
  EXPECT_TRUE(written.atol.value);   // missing: the default, as written too

  Job<> const job = dao::resolve(written, props);
  EXPECT_EQ(job.jobs, 6);
  EXPECT_EQ(job.atol, 1e-13);
  EXPECT_EQ(job.mode, Mode::static_);
  ASSERT_EQ(job.steps.size(), 3u);
  EXPECT_EQ(job.steps[0].n, 2);
  EXPECT_EQ(job.steps[1].n, 6);
  EXPECT_EQ(job.steps[2].n, 1);
  EXPECT_EQ(job.limits.at(0).first, "cpu");
  EXPECT_EQ(job.limits.at(0).second, 1e-9);
  EXPECT_EQ(job.limits.at(1).second, 0.5);
  EXPECT_EQ(job.fixed.n.value, 6);  // a fixed written member is resolved too, its raw kept
  EXPECT_EQ(job.fixed.n.raw, "${n}");
  EXPECT_EQ(job.retries, 3);
  ASSERT_EQ(job.quota.index(), 0u);  // a map picks the entries alternative
  EXPECT_EQ(std::get<0>(job.quota).at(0).second, 2);

  auto unset = written;
  unset.retries.reset();  // absent stays absent, not the destination's default
  EXPECT_FALSE(dao::resolve(unset, props).retries);

  auto const s = dao::read<Job<dao::written>>(YAML::Load("name: x\nquota: plenty"), "job.yaml");
  EXPECT_EQ(std::get<1>(s.quota), "plenty");

  auto const bad = dao::read<Job<dao::written>>(
      YAML::Load("name: x\nsteps:\n- name: s\n  n: ${mode}"), "job.yaml");
  try {
    (void)dao::resolve(bad, props);
    FAIL();
  } catch (dao::Exception const& e) {
    EXPECT_NE(std::string{e.what()}.find("job.yaml.steps[0].n: not a number in range: static"),
              std::string::npos)
        << e.what();
  }
}

namespace {
struct DepRef {
  std::optional<std::string> name, local;
  static auto fields(auto& self) {
    return std::tuple{dao::kv{"name", self.name}, dao::kv{"local", self.local}};
  }
};
struct Deps {  // maiken's dep: lines of names, or a list of maps; init: anything
  std::variant<std::vector<DepRef>, std::vector<std::string>> dep;
  YAML::Node init;
  static auto fields(auto& self) {
    return std::tuple{dao::kv{"dep", self.dep}, dao::kv{"init", self.init}};
  }
};
}  // namespace

TEST(DaoYaml, listsByTheirElements) {
  auto const maps = dao::read<Deps>(YAML::Load("dep: [{name: a}, {local: ../b}]"), "x");
  ASSERT_EQ(maps.dep.index(), 0u);
  EXPECT_EQ(std::get<0>(maps.dep).at(1).local, "../b");
  auto const names = dao::read<Deps>(YAML::Load("dep: [a, b]"), "x");
  ASSERT_EQ(names.dep.index(), 1u);
  EXPECT_EQ(std::get<1>(names.dep).size(), 2u);
  auto const lines = dao::read<Deps>(YAML::Load("dep: |\n  a\n  b"), "x");
  EXPECT_EQ(std::get<1>(lines.dep), (std::vector<std::string>{"a", "b"}));
}

TEST(DaoYaml, aValueOnItsOwn) {
  using Entry = std::variant<DepRef, std::string>;
  auto const list = dao::read<std::vector<Entry>>(YAML::Load("[a, {name: b}]"), "x");
  ASSERT_EQ(list.size(), 2u);
  EXPECT_EQ(std::get<1>(list[0]), "a");
  EXPECT_EQ(std::get<0>(list[1]).name, "b");
  EXPECT_EQ(dao::read<int>(YAML::Load("7"), "x"), 7);
  EXPECT_THROW(dao::read<int>(YAML::Load("seven"), "x"), dao::Exception);
}

TEST(DaoYaml, rawNode) {
  auto const doc = YAML::Load("init: {k: v, l: [1, 2]}");
  auto const before = YAML::Dump(doc);
  auto const d = dao::read<Deps>(doc, "x");
  ASSERT_TRUE(d.init.IsMap());
  EXPECT_EQ(d.init["l"].size(), 2u);
  EXPECT_EQ(YAML::Dump(doc), before);  // the file's tree untouched
}

TEST(DaoYaml, variantMap) {
  auto const p = read("name: x\nsrc: {paths: src, skip: [a, b]}");
  ASSERT_EQ(p.src.index(), 1u);
  EXPECT_EQ(std::get<1>(p.src).skip, (std::vector<std::string>{"a", "b"}));
}

TEST(DaoYaml, errorsNameWhere) {
  auto const has = [](std::string const& s, std::string const& part) {
    return s.find(part) != std::string::npos;
  };
  EXPECT_TRUE(has(error("parent: x"), "mkn.yaml:profile[0].name: required"));
  EXPECT_TRUE(has(error("name: x\nnope: 1"), "unexpected key nope"));
  try {  // newer yaml-cpp rejects duplicate keys itself, while loading
    EXPECT_TRUE(has(error("name: x\nname: y"), "duplicate key name"));
  } catch (YAML::Exception const&) {
  }
  EXPECT_TRUE(has(error("name: [x]"), "profile[0].name: a value expected"));
  EXPECT_TRUE(has(error("name: x\nmode: dynamic"), "dynamic is not one of none, static, shared"));
  EXPECT_TRUE(has(error("name: x\nthreads: 70000"), "threads: not a number in range"));
  EXPECT_TRUE(has(error("name: x\ninstall: yes"), "install: true or false"));
  EXPECT_TRUE(has(error("name: x\natol: 1e-14x"), "atol: not a number in range"));
  EXPECT_TRUE(has(error("name: x\natol: +-2.5"), "atol: not a number in range: +-2.5"));
  EXPECT_TRUE(has(error("name: x\nthreads: ++2"), "threads: not a number in range: ++2"));
  EXPECT_EQ(read("name: x\nthreads: +2").threads, 2);
  EXPECT_TRUE(has(error("name: x\njobs: four"), "jobs: not a number in range: four"));
  EXPECT_EQ(error("name: x\njobs: 1${n}"), "");  // a property: no error until resolved
  EXPECT_TRUE(has(error("name: x\nrtol: 1e999"), "rtol: not a number in range"));
  EXPECT_TRUE(has(error("name: x\nif_arg: {mac: -x}"), "if_arg.mac: not a condition"));
  EXPECT_TRUE(has(error("name: x\nenv: [{name: A}]"), "env[0].value: required"));
  EXPECT_TRUE(has(error("name: x\ndep: [{version: '1'}]"), "dep[0]: name or local"));
  EXPECT_TRUE(has(error("name: x\nsrc: {nope: 1}"), "src.nope") ||
              has(error("name: x\nsrc: {nope: 1}"), "unexpected key nope"));
}

TEST(DaoYaml, signedInfinitiesBoolListsAndValueKeys) {
  auto const inf = std::numeric_limits<double>::infinity();
  for (auto const* s : {".inf", "+.inf", "+.Inf", "+.INF"})
    EXPECT_EQ(dao::read<double>(YAML::Load(s), "x"), inf) << s;
  EXPECT_EQ(dao::read<double>(YAML::Load("-.INF"), "x"), -inf);
  EXPECT_EQ(dao::read<std::vector<bool>>(YAML::Load("[true, false, true]"), "x"),
            (std::vector<bool>{true, false, true}));
  EXPECT_THROW(dao::read<std::vector<bool>>(YAML::Load("[true, yes]"), "x"), dao::Exception);
  EXPECT_EQ(dao::read<dao::entries<int>>(YAML::Load("a: 1"), "x").at(0).first, "a");
  EXPECT_THROW(dao::read<dao::entries<int>>(YAML::Load("? [a, b]\n: 1"), "x"), dao::Exception);
  EXPECT_THROW(dao::read<dao::entries<int>>(YAML::Load("? {a: b}\n: 1"), "x"), dao::Exception);
}
