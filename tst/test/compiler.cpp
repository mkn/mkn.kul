

#include "test_common.hpp"

#include "mkn/kul/cli.hpp"
#include "mkn/kul/env.hpp"
#include "mkn/kul/lang/cpp/compilers.hpp"
#include "mkn/kul/lang/cpp/gcc.hpp"
#include "mkn/kul/lang/cpp/nvcc.hpp"
#include "mkn/kul/lang/compiler.hpp"
#include "mkn/kul/lang/dependencies.hpp"
#include "mkn/kul/lang/def.hpp"
#include "mkn/kul/io.hpp"
#include "mkn/kul/os.hpp"
#include "mkn/kul/proc.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {
using mkn::kul::lang::CompilationInfo;
using mkn::kul::lang::Mode;
using mkn::kul::lang::cpp::CCompiler;
using mkn::kul::lang::cpp::CCompiler_Type;
using mkn::kul::lang::cpp::Compilers;
using mkn::kul::lang::cpp::GccCompiler;
using mkn::kul::lang::cpp::NvccCompiler;

struct StubCompilerState : mkn::kul::lang::CompilerState {
  void add(mkn::kul::lang::AbstractCompilerInput const&) override {}
};

struct StubContext : mkn::kul::lang::Context {
  mkn::kul::lang::ContextState s;
  StubCompilerState cs;
  mkn::kul::lang::ContextState state() const override { return s; }
  mkn::kul::lang::CompilerState& compilerState() override { return cs; }
  void per_compiler_command(CompileHook) override {}
  std::string compileCommandFor(std::string const&) const override { return ""; }
};

CompilationInfo info(std::string const& prefix, std::string const& ext) {
  CompilationInfo i;
  i.lib_prefix = prefix;
  i.lib_ext = ext;
  i.obj_ext = "o";
  return i;
}

GccCompiler const* gcc_like(std::string const& comp) {
  return dynamic_cast<GccCompiler const*>(Compilers::INSTANCE().get(comp));
}

// dry run, returns the command that would be run
std::string link(CompilationInfo const& ci, Mode const mode, std::vector<std::string> const& libs,
                 bool const lib, std::string const& linker = "clang++") {
  StubContext ctx;
  ctx.s.compileEnv.compilationInfo = ci;
  std::string const linkerEnd, out = "bin/test_link/out";
  std::vector<std::filesystem::path> stars;
  std::vector<std::string> objects, libPaths;
  mkn::kul::lang::LinkDAO dao{ctx,     linker, linkerEnd, out,  stars,
                              objects, libs,   libPaths,  mode, true};
  auto const* cc = gcc_like(linker);
  EXPECT_TRUE(cc);
  auto const pc = lib ? cc->buildLibrary(dao) : cc->buildExecutable(dao);
  if (pc.exception()) std::rethrow_exception(pc.exception());
  return pc.cmd();
}
}  // namespace

TEST(CompilerTests, ModeToStringIsModeFromsInverse) {
  using mkn::kul::lang::Mode;
  for (auto const mode : {Mode::NONE, Mode::STAT, Mode::SHAR})
    EXPECT_EQ(mkn::kul::lang::mode_from(to_string(mode)), mode);
  EXPECT_EQ(to_string(Mode::STAT), "static");
  EXPECT_EQ(to_string(Mode::SHAR), "shared");
  EXPECT_EQ(to_string(Mode::NONE), "none");
  EXPECT_EQ(to_string(Mode::SHAR, "dll", "lib"), "dll");
  EXPECT_EQ(mkn::kul::lang::mode_from(to_string(Mode::STAT, "dll", "lib"), "dll", "lib"),
            Mode::STAT);
}

TEST(CompilerTests, ClangResolvesToClangFamily) {
  EXPECT_EQ("clang", Compilers::INSTANCE().base("clang"));
  EXPECT_EQ("clang++", Compilers::INSTANCE().base("clang++"));
}

// the scanner of a compiler string: version suffix kept, target prefix and flags dropped
TEST(CompilerTests, ClangScanDepsBesideTheCompiler) {
  using mkn::kul::lang::cpp::ClangCompiler;
  auto const keep = [](char const* const v) {
    return mkn::kul::env::EXISTS(v) ? std::optional<std::string>{mkn::kul::env::GET(v)}
                                    : std::nullopt;
  };
  auto const cxx = keep("CXX"), scan = keep("MKN_CLANG_SCAN_DEPS");
  mkn::kul::env::SET("CXX", nullptr);
  mkn::kul::env::SET("MKN_CLANG_SCAN_DEPS", nullptr);

  EXPECT_EQ("clang-scan-deps", ClangCompiler::scanDeps("clang++ -std=c++20"));
  EXPECT_EQ("clang-scan-deps-22", ClangCompiler::scanDeps("ccache clang++-22 -fPIC"));
  EXPECT_EQ("/opt/llvm/bin/clang-scan-deps-22", ClangCompiler::scanDeps("/opt/llvm/bin/clang-22"));
#if defined(_WIN32)  // a backslash separates only there; compiler strings are split as a shell
                     //  does, so a settings file writes it doubled (or /)
  EXPECT_EQ(R"(C:\llvm\clang-scan-deps-22)", ClangCompiler::scanDeps(R"(C:\\llvm\\clang++-22)"));
#endif
  EXPECT_EQ("clang-scan-deps-18", ClangCompiler::scanDeps("x86_64-linux-gnu-clang++-18"));
  mkn::kul::env::SET("CXX", "clang++-19 -O2");
  EXPECT_EQ("clang-scan-deps-19", ClangCompiler::scanDeps("clang++"));
  mkn::kul::env::SET("MKN_CLANG_SCAN_DEPS", "/my/scanner");
  EXPECT_EQ("/my/scanner", ClangCompiler::scanDeps("clang++"));

  mkn::kul::env::SET("CXX", cxx ? cxx->c_str() : nullptr);
  mkn::kul::env::SET("MKN_CLANG_SCAN_DEPS", scan ? scan->c_str() : nullptr);
}

// a compiler string, or CC / CXX / LD, that is an existing file whole is that file: on Windows a
//  path with single backslashes (as environment variables hold them), anywhere one with spaces
TEST(CompilerTests, CommandNamingAFileIsTheFile) {
  auto const dir = std::filesystem::temp_directory_path() / "mkn kul command";
  std::filesystem::create_directories(dir);
  auto const file = (dir / "my clang++.exe").string();  // native separators
  {
    mkn::kul::io::Writer{file} << "";
  }
  using mkn::kul::lang::commandArgs;
  EXPECT_EQ(std::vector<std::string>{file}, commandArgs(file));
  EXPECT_EQ((std::vector<std::string>{"clang++", "-m64"}), commandArgs("clang++ -m64"));
  EXPECT_EQ(file, Compilers::INSTANCE().identify(file).binary);

  auto const ld = mkn::kul::env::EXISTS("LD") ? std::optional<std::string>{mkn::kul::env::GET("LD")}
                                              : std::nullopt;
  mkn::kul::env::SET("LD", file.c_str());
  auto const cmd = link(info("lib", "so"), Mode::NONE, {}, false);  // dry run, LD as the linker
  mkn::kul::env::SET("LD", ld ? ld->c_str() : nullptr);
  EXPECT_NE(std::string::npos, cmd.find(file)) << cmd;
  std::filesystem::remove_all(dir);
}

// dependency files as gcc / clang (-MMD -MF), nvcc and MSVC (-sourceDependencies) write them
TEST(CompilerTests, DependencyFilesRead) {
  using V = std::vector<std::string>;
  namespace deps = mkn::kul::lang::dependencies;
  EXPECT_EQ((V{"a.cpp", "h.hpp", "my dir/x.h", "$p.h"}),
            deps::make("bin/a.o: a.cpp h.hpp \\\n  my\\ dir/x.h $$p.h\n"));
  EXPECT_EQ((V{"a.cu", "/usr/cuda/x.h", "h.hpp"}),  // nvcc: a space before the colon
            deps::make("a.o : a.cu \\\n    /usr/cuda/x.h \\\n    h.hpp\n"));
  EXPECT_EQ((V{R"(C:\s\a.cpp)", "C:/s/h.hpp"}),  // Windows: drive colons, backslash separators
            deps::make("C:\\b\\a.o: C:\\s\\a.cpp \\\r\n C:/s/h.hpp\r\n"));
  EXPECT_EQ((V{"a.cpp"}), deps::make("a.o: a.cpp\nh.hpp:\n"));  // the first rule only
  // gcc 14's escapes (a.cpp including "tab<TAB>here.h", "bs\ sp.h", "mid\dle.h", "sp ace.h"): a
  //  run of backslashes before a space or tab is halved, an odd one escapes it
  EXPECT_EQ((V{"a.cpp", "tab\there.h", R"(bs\ sp.h)", R"(mid\dle.h)", "sp ace.h"}),
            deps::make("a.o: a.cpp tab\\\there.h bs\\\\\\ sp.h mid\\dle.h sp\\ ace.h\n"));
  EXPECT_EQ((V{R"(C:\src\ my.h)", R"(x\)", "y"}), deps::make("a.o: C:\\src\\\\\\ my.h x\\\\ y\n"));
  EXPECT_EQ(V{}, deps::make(""));

  auto const json = R"({
    "Version": "1.2",
    "Data": {
      "Source": "c:\\src\\a b\\a.cpp",
      "ProvidedModule": "",
      "Includes": [ "c:\\src\\h.hpp" , "c:\\inc\\q\"uote\u00e9.h" ],
      "ImportedModules": [], "ImportedHeaderUnits": []
    }
  })";
  EXPECT_EQ((V{R"(c:\src\a b\a.cpp)", R"(c:\src\h.hpp)", "c:\\inc\\q\"uote\xc3\xa9.h"}),
            deps::msvc(json));
  EXPECT_EQ(V{}, deps::msvc("{}"));
  EXPECT_EQ((V{"C:/src/\xF0\x9F\x98\x80.cpp"}),  // a surrogate pair: one character
            deps::msvc(R"({"Source": "C:/src/\uD83D\uDE00.cpp"})"));

  auto const* gcc = gcc_like("g++");
  ASSERT_TRUE(gcc);
  EXPECT_EQ((V{"-MMD", "-MF", "x.d"}), gcc->dependencyArgs("x.d"));
  EXPECT_FALSE(gcc->dependencies("no such file.d"));
}

// clang on Windows targets the MSVC ABI: its driver resolves "-lfoo" by
// searching for "foo.lib" (COFF/MSVC convention), not "libfoo.a" (GNU
// convention) - the archive mkn produces for it must match, or linking fails
// even though the archive itself built fine.
TEST(CompilerTests, ClangStaticLibNameMatchesPlatformLinkConvention) {
  auto const* cc = dynamic_cast<CCompiler const*>(Compilers::INSTANCE().get("clang++"));
  ASSERT_TRUE(cc);
#ifdef _WIN32
  EXPECT_EQ("parse.yaml.lib", cc->staticLib("parse.yaml"));
#else
  EXPECT_EQ("libparse.yaml.a", cc->staticLib("parse.yaml"));
#endif
}

TEST(CompilerTests, GccStaticLibNameIsAlwaysGnuConvention) {
  auto const* cc = dynamic_cast<CCompiler const*>(Compilers::INSTANCE().get("g++"));
  ASSERT_TRUE(cc);
  EXPECT_EQ("libparse.yaml.a", cc->staticLib("parse.yaml"));
}

// -l<name> finds lib<name>.so/.dylib only, except on Windows where it is the
// import lib <name>.lib whatever the dll is named.
TEST(CompilerTests, LinkableByName) {
  EXPECT_TRUE(GccCompiler::linkableByName(info("lib", ".so")));
  EXPECT_TRUE(GccCompiler::linkableByName(info("lib", ".dylib")));
#ifdef _WIN32
  EXPECT_TRUE(GccCompiler::linkableByName(info("", ".dll")));
  EXPECT_TRUE(GccCompiler::linkableByName(info("", ".cp313-win_amd64.pyd")));
#else
  EXPECT_FALSE(GccCompiler::linkableByName(info("", ".cpython-313-x86_64-linux-gnu.so")));
  EXPECT_FALSE(GccCompiler::linkableByName(info("lib", ".so.1")));
#endif
}

// A soname only on ELF and only for libs -l can't find (they are linked by
// path), lld-link on Windows takes "-soname" args as input files.
TEST(CompilerTests, SharedLibSoname) {
  EXPECT_EQ(std::string::npos, link(info("lib", ".so"), Mode::SHAR, {}, true).find("soname"));
#ifdef _WIN32
  EXPECT_EQ(std::string::npos, link(info("", ".dll"), Mode::SHAR, {}, true).find("soname"));
#elif !defined(__APPLE__)
  auto const cmd = link(info("", ".cpython-test.so"), Mode::SHAR, {}, true);
  EXPECT_NE(std::string::npos, cmd.find("-Wl,-soname,out.cpython-test.so")) << cmd;
#endif
}

TEST(CompilerTests, LinkLibsByPathOrName) {
  auto const cmd = link(info("lib", ".so"), Mode::SHAR, {"foo", "dir/bar.cpython-test.so"}, false);
  EXPECT_NE(std::string::npos, cmd.find("-lfoo")) << cmd;
  EXPECT_NE(std::string::npos, cmd.find("bar.cpython-test.so")) << cmd;
  EXPECT_EQ(std::string::npos, cmd.find("-ldir")) << cmd;
}

TEST(CompilerTests, NvccIsItsOwnCompiler) {
#ifdef _WIN32  // compiler paths with backslashes are not identified, see cli::asArgs
  std::vector<std::string> const comps{"nvcc"};
#else
  std::vector<std::string> const comps{"nvcc", "/usr/local/cuda/bin/nvcc"};
#endif
  for (auto const& comp : comps) {
    auto const* cc = dynamic_cast<NvccCompiler const*>(Compilers::INSTANCE().get(comp));
    ASSERT_TRUE(cc) << comp;
    EXPECT_EQ(CCompiler_Type::NVCC, cc->type());
  }
}

// nvcc rejects gcc options, host compiler options go through -Xcompiler
TEST(CompilerTests, NvccFlagsAreNvccOptions) {
  auto const* cc = gcc_like("nvcc");
  ASSERT_TRUE(cc);
  for (std::uint8_t i = 0; i < 10; ++i) {
    std::vector<std::string> const flags_set{cc->compilerOptimization(i), cc->compilerWarning(i)};
    for (auto const& flags : flags_set) {
      auto const args = mkn::kul::cli::asArgs(flags);
      for (std::size_t a = 0; a < args.size(); ++a)
        for (auto const* const gcc_only : {"-funroll-loops", "-march", "-Wall", "-pedantic"})
          if (args[a].rfind(gcc_only, 0) == 0) {
            EXPECT_TRUE(a > 0 && args[a - 1] == "-Xcompiler") << int{i} << ": " << flags;
          }
    }
  }
  EXPECT_EQ("-O3 -Xcompiler -funroll-loops,-march=native,-mtune=native",
            cc->compilerOptimization(9));
  EXPECT_EQ("-Xcompiler -Wall,-Wextra,-Werror -Werror all-warnings", cc->compilerWarning(9));
}

// nvcc rejects -Wl, linker options go through -Xlinker
TEST(CompilerTests, NvccLinkerOptions) {
#if !defined(_WIN32) && !defined(__APPLE__)
  auto const cmd = link(info("", ".cpython-test.so"), Mode::SHAR, {}, true, "nvcc");
  EXPECT_NE(std::string::npos, cmd.find("-Xlinker=-soname,out.cpython-test.so")) << cmd;
  EXPECT_EQ(std::string::npos, cmd.find("-Wl,")) << cmd;
#endif
}

// a linker's output is captured, not written to the terminal: parallel links print it whole
TEST(CompilerTests, LinkOutputIsCaptured) {
#if !defined(_WIN32)
  StubContext ctx;
  ctx.s.compileEnv.compilationInfo = info("lib", ".so");
  std::string const linkerEnd = "--mkn-kul-unknown-option", out = "bin/test_link/captured";
  std::vector<std::filesystem::path> stars;
  std::vector<std::string> objects, libs, libPaths;
  mkn::kul::lang::LinkDAO dao{ctx,     "g++", linkerEnd, out,        stars,
                              objects, libs,  libPaths,  Mode::NONE, false};
  auto const* cc = gcc_like("g++");
  ASSERT_TRUE(cc);
  auto const pc = cc->buildExecutable(dao);
  EXPECT_TRUE(pc.exception());
  EXPECT_NE(std::string::npos, pc.errs().find("mkn-kul-unknown-option")) << pc.errs();
  EXPECT_NE(std::string::npos, pc.cmd().find("mkn-kul-unknown-option")) << pc.cmd();
#endif
}

// the object files of a directory, not a "*.o" only a shell would expand
TEST(CompilerTests, ObjectFilesOfDir) {
  mkn::kul::Dir const d("bin/test_link/objs");
  d.mk();
  for (auto const* const n : {"b.o", "a.o", "c.txt"})
    mkn::kul::io::Writer(mkn::kul::File(n, d).full()) << "";
  auto const objs = CCompiler::objectFiles(info("lib", ".so"), d.real());
  ASSERT_EQ(2u, objs.size());
  EXPECT_NE(std::string::npos, objs[0].find("a.o")) << objs[0];
  EXPECT_NE(std::string::npos, objs[1].find("b.o")) << objs[1];
  EXPECT_TRUE(CCompiler::objectFiles(info("lib", ".so"), "bin/test_link/none").empty());
}

// a link of a directory's objects, started without a shell
TEST(CompilerTests, LinkObjectsOfDir) {
#if !defined(_WIN32)
  mkn::kul::Dir const d("bin/test_link/main_objs");
  d.mk();
  mkn::kul::File const src("main.cpp", d);
  mkn::kul::io::Writer(src.full()) << "int main() { return 0; }\n";
  mkn::kul::Process c("g++");
  c << "-c" << src.escm() << "-o" << mkn::kul::File("main.o", d).escm();
  c.start();

  StubContext ctx;
  ctx.s.compileEnv.compilationInfo = info("lib", ".so");
  std::string const linkerEnd, out = "bin/test_link/main_objs_exe";
  std::vector<std::filesystem::path> stars{d.path()};
  std::vector<std::string> objects, libs, libPaths;
  mkn::kul::lang::LinkDAO dao{ctx,     "g++", linkerEnd, out,        stars,
                              objects, libs,  libPaths,  Mode::NONE, false};
  auto const* cc = gcc_like("g++");
  ASSERT_TRUE(cc);
  auto const pc = cc->buildExecutable(dao);
  EXPECT_FALSE(pc.exception()) << pc.errs();
  EXPECT_TRUE(mkn::kul::File(out));
#endif
}

// a level's flags as named parts, joined into the same string as before
TEST(CompilerTests, FlagParts) {
  using mkn::kul::lang::Flags;
  auto const names = [](Flags const& f) {
    std::string s;
    for (auto const& p : f.parts()) s += p.name + ";";
    return s;
  };

  auto const* gcc = gcc_like("g++");
  ASSERT_TRUE(gcc);
  auto const o9 = gcc->compilerOptimizationFlags(9);
  EXPECT_EQ(o9.str(), gcc->compilerOptimization(9));
#if defined(__linux__)
  EXPECT_EQ("optimise;arch;lto;", names(o9));
  EXPECT_EQ("-O3 -funroll-loops -march=native -mtune=native -flto=auto", o9.str());
  EXPECT_EQ("-flto=auto", gcc->linkerOptimizationBin(9));
  EXPECT_EQ("lto;", names(gcc->linkerOptimizationLibFlags(9)));
#endif
  EXPECT_EQ("-O3 -funroll-loops -march=native -mtune=native", o9.without("lto").str());
  // a plain string level is one part, named after its kind
  EXPECT_EQ("optimise;", names(gcc->compilerOptimizationFlags(2)));
  EXPECT_EQ("warn;", names(gcc->compilerWarningFlags(9)));
  EXPECT_EQ("", names(gcc->compilerOptimizationFlags(0)));  // "", no parts

  Flags f = o9;
  f.set("optimise", "-O2").set("lto", "").set("extra", "-fno-strict-aliasing");
  EXPECT_EQ("-O2 -march=native -mtune=native -fno-strict-aliasing", f.str());
  EXPECT_EQ("optimise;arch;extra;", names(f));
}

// a Context that can't leave flag parts out gives the full command
TEST(CompilerTests, ContextCompileCommandWithoutDefaultsToFull) {
  struct NoParts : mkn::kul::lang::CompilerState {
    void add(mkn::kul::lang::AbstractCompilerInput const&) override {}
  };
  struct Ctx : mkn::kul::lang::Context {
    NoParts cs;
    mkn::kul::lang::ContextState state() const override { return {}; }
    mkn::kul::lang::CompilerState& compilerState() override { return cs; }
    void per_compiler_command(CompileHook) override {}
    std::string compileCommandFor(std::string const& in) const override { return "cc -flto " + in; }
  } ctx;
  mkn::kul::lang::Context const& c = ctx;
  EXPECT_EQ("cc -flto a.cpp", c.compileCommandFor("a.cpp", {"lto"}));
}

// a directory, its name with a space too: one -I argument as it is; a file: -include and the file
TEST(CompilerTests, GccIncludeArgs) {
  auto const base = std::filesystem::temp_directory_path() / "mkn_kul_test with space";
  std::filesystem::create_directories(base / "inc");
  mkn::kul::io::Writer((base / "pre.hpp").string()) << "";
  {  // left before removing it: Windows does not remove a working directory
    mkn::kul::os::PushDir const pushd(base.string());
    EXPECT_EQ(GccCompiler{}.includeArgs("inc"), std::vector<std::string>{"-Iinc"});
    EXPECT_EQ(GccCompiler{}.includeArgs(base.string()),
              std::vector<std::string>{"-I" + base.string()});
    EXPECT_EQ(GccCompiler{}.includeArgs("pre.hpp"),
              (std::vector<std::string>{"-include", "pre.hpp"}));
  }
  std::filesystem::remove_all(base);
}
