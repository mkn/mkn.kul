#include "test_common.hpp"

#include "mkn/kul/dao.hpp"
#include "mkn/kul/dao/cli.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// a cut of maiken's command line
namespace {
namespace dao = mkn::kul::dao;
namespace cli = mkn::kul::dao::cli;

enum class Command : std::uint8_t { build, run, clean };
}  // namespace

template <>
struct mkn::kul::dao::names<Command> {
  static constexpr std::string_view of[] = {"build", "run", "clean"};
};

namespace {
struct Cli {
  std::vector<Command> commands = {};
  std::optional<std::string> arg = {}, profile = {};
  cli::maybe<std::string> dep = {};
  cli::maybe<unsigned short> threads = {}, opt = {};
  bool shared = false, statik = false;
  cli::count version = {};
  std::vector<std::string> rest = {};

  static auto options(auto& self) {
    return std::tuple{cli::commands<Command>{self.commands},
                      cli::opt{'a', "arg", self.arg, "compile arguments"},
                      cli::opt{'p', "profile", self.profile},
                      cli::opt{'d', "dep", self.dep},
                      cli::opt{'t', "threads", self.threads},
                      cli::opt{'O', "optimise", self.opt},
                      cli::opt{'S', "shared", self.shared},
                      cli::opt{'K', "static", self.statik},
                      cli::opt{'v', "version", self.version, "", 2},
                      cli::rest{self.rest}};
  }
};

Cli parse(std::vector<std::string> const& words) { return cli::parse<Cli>(words); }

std::string error(std::vector<std::string> const& words) {
  try {
    parse(words);
  } catch (dao::Exception const& e) {
    return e.what();
  }
  return "";
}
}  // namespace

TEST(DaoCli, commandsAnyOrder) {
  auto const c = parse({"run", "-a", "-O3", "build"});  // -a's value is the next word, whatever
  EXPECT_EQ(c.commands, (std::vector<Command>{Command::run, Command::build}));
  EXPECT_EQ(c.arg, "-O3");
  EXPECT_NE(error({"bild"}).find("unknown command bild"), std::string::npos);
}

TEST(DaoCli, clusters) {  // -dtKa x: d, t, K flags as their rest is no value of theirs, a takes x
  auto const c = parse({"build", "-dtKa", "-g"});
  EXPECT_TRUE(c.dep.given && !c.dep.value);
  EXPECT_TRUE(c.threads.given && !c.threads.value);
  EXPECT_TRUE(c.statik);
  EXPECT_EQ(c.arg, "-g");

  auto const o = parse({"-dtOp", "test"});  // O's rest "p" is no number
  EXPECT_TRUE(o.opt.given && !o.opt.value);
  EXPECT_EQ(o.profile, "test");
}

TEST(DaoCli, typedOptionalValues) {
  EXPECT_EQ(parse({"-O2"}).opt.value, 2);
  EXPECT_EQ(parse({"-tO2"}).opt.value, 2);
  EXPECT_EQ(parse({"-t", "8", "build"}).threads.value, 8);
  auto const c = parse({"-t", "build"});  // not a number: build is the command
  EXPECT_TRUE(c.threads.given && !c.threads.value);
  EXPECT_EQ(c.commands, (std::vector<Command>{Command::build}));
  EXPECT_EQ(parse({"--threads=4"}).threads.value, 4);
  EXPECT_EQ(parse({"--threads", "4"}).threads.value, 4);
  EXPECT_NE(error({"-t=x"}).find("-t: not a number in range: x"), std::string::npos);
}

TEST(DaoCli, stringOptionalValues) {
  EXPECT_EQ(parse({"-d", "a[x],b"}).dep.value, "a[x],b");
  auto const c = parse({"-d", "build"});  // a command, not the value
  EXPECT_TRUE(c.dep.given && !c.dep.value);
  EXPECT_EQ(c.commands.size(), 1u);
  EXPECT_FALSE(parse({"-d", "-K"}).dep.value);
  EXPECT_EQ(parse({"-d=build"}).dep.value, "build");
  EXPECT_EQ(parse({"-d", ""}).dep.value, "");  // an empty word is a value
}

TEST(DaoCli, countsAndRepeats) {
  EXPECT_EQ(parse({"-vv"}).version.times, 2u);
  EXPECT_NE(error({"-vvv"}).find("given 3 times, at most 2"), std::string::npos);
  EXPECT_NE(error({"-t", "1", "-t", "2"}).find("-t given 2 times, at most 1"), std::string::npos);
  EXPECT_NE(error({"-S=1"}).find("-S takes no value"), std::string::npos);
  EXPECT_NE(error({"-Z"}).find("unknown argument -Z"), std::string::npos);
  EXPECT_NE(error({"-a"}).find("value expected for -a"), std::string::npos);
}

TEST(DaoCli, rest) {
  auto const c = parse({"run", "--", "-x", "build"});
  EXPECT_EQ(c.rest, (std::vector<std::string>{"-x", "build"}));
  EXPECT_EQ(c.commands.size(), 1u);
}
