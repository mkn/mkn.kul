/**
Copyright (c) 2026, Philip Deegan.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

    * Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above
copyright notice, this list of conditions and the following disclaimer
in the documentation and/or other materials provided with the
distribution.
    * Neither the name of Philip Deegan nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/
#ifndef MKN_KUL_LANG_CPP_GCC_HPP
#define MKN_KUL_LANG_CPP_GCC_HPP

#include "mkn/kul/lang/compiler.hpp"
#include "mkn/kul/lang/dependencies.hpp"
#include "mkn/kul/string.hpp"
#include "mkn/kul/defs.hpp"
#include "mkn/kul/env.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/os.hpp"
#include "mkn/kul/proc.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <system_error>
#include <unordered_set>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <cstddef>

namespace mkn::kul::lang::cpp {

class Exception : public mkn::kul::Exception {
 public:
  Exception(char const* f, int const l, std::string s) : mkn::kul::Exception(f, l, s) {}
};

enum class CCompiler_Type : uint16_t { NON = 0, GCC = 1, CLANG = 2, ICC = 3, WIN = 5, NVCC = 6 };

class CCompiler : public Compiler {
 public:
  virtual ~CCompiler() {}
  virtual std::string staticLib(std::string const& lib) const = 0;
  bool sourceIsBin() const override { return false; }

  // Throws for a fileType that is neither a recognised C nor C++ extension -
  // callers no longer need their own recognised/unrecognised branching.
  std::string executableFor(std::string const& fileType) const {
    if (isCSource(fileType)) return ccBinary();
    if (isCxxSource(fileType)) return cxxBinary();
    KEXCEPT(Exception, "Unrecognised file type: " + fileType);
  }

  static std::string libName(CompilationInfo const& info, std::string const& lib) {
    return info.lib_prefix + lib + info.lib_ext;
  }
  static std::string oType(CompilationInfo const& info) { return info.obj_ext; }
  // the directory of a link output, the working directory if out names none
  static std::filesystem::path outDir(std::string const& out) {
    auto const dir = std::filesystem::path(out).parent_path();
    return dir.empty() ? std::filesystem::path(mkn::kul::env::CWD()) : dir;
  }
  // creates the directory of a link output
  static void mkOutDir(std::string const& out) {
    std::error_code ec;
    std::filesystem::create_directories(outDir(out), ec);
  }
  // the object files in dir, sorted: processes start without a shell, so a "*.o" would not be
  //  expanded
  static std::vector<std::string> objectFiles(CompilationInfo const& info, std::string const& dir) {
    std::vector<std::string> objs;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return objs;
    std::string const ext = "." + info.obj_ext;
    for (auto const& f : mkn::kul::fsys::files(dir)) {
      auto const name = f.filename().string();
      if (name.size() > ext.size() && name.ends_with(ext))
        objs.emplace_back(mkn::kul::fsys::mini(f));
    }
    std::sort(objs.begin(), objs.end());
    return objs;
  }

  virtual CCompiler_Type type() const = 0;

  static std::string CC(std::string deFault) {
    return mkn::kul::env::EXISTS("CC") ? mkn::kul::env::GET("CC") : deFault;
  }
  static std::string CXX(std::string deFault) {
    return mkn::kul::env::EXISTS("CXX") ? mkn::kul::env::GET("CXX") : deFault;
  }
  static std::string LD(std::string deFault) {
    return mkn::kul::env::EXISTS("LD") ? mkn::kul::env::GET("LD") : deFault;
  }
  // var (CC / CXX / LD) as arguments when set (commandArgs: it may carry flags), else deFault
  static std::vector<std::string> envCommand(char const* var, std::vector<std::string> deFault) {
    return mkn::kul::env::EXISTS(var) ? commandArgs(mkn::kul::env::GET(var)) : std::move(deFault);
  }

 protected:
  CCompiler(int const& v) : Compiler(v) {}

  virtual std::string ccBinary() const = 0;
  virtual std::string cxxBinary() const = 0;

  static bool isCSource(std::string const& fileType) {
    return mkn::kul::String::NO_CASE_CMP(fileType, "c") ||
           mkn::kul::String::NO_CASE_CMP(fileType, "h");
  }
  static bool isCxxSource(std::string const& fileType) {
    for (auto const& ext : {"cpp", "cc", "cxx", "hpp", "hh", "hxx"})
      if (mkn::kul::String::NO_CASE_CMP(fileType, ext)) return true;
    return false;
  }
};

// compileSource/buildExecutable/buildLibrary are declared only - defined out
// of line in lang/cpp/compilers.hpp, since they resolve the linker/compiler
// binary via Compilers::INSTANCE(), which needs this class complete first.
// link time optimisation at the highest optimisation level (-O 9), compile and link: inlining
//  across translation units, as optimised python modules get from pybind11 / nanobind builds.
//  Linux only: Apple's and Windows' toolchains differ.
#if defined(__linux__)
inline constexpr char const* GCC_LTO = "-flto=auto";
inline constexpr char const* CLANG_LTO = "-flto=thin";
#else
inline constexpr char const* GCC_LTO = "";
inline constexpr char const* CLANG_LTO = "";
#endif

class GccCompiler : public CCompiler {
 public:
  GccCompiler(int const& v = 0) : CCompiler(v) {
    m_optimise_c.insert({{0, ""},
                         {1, "-O1"},
                         {2, "-O2"},
                         {3, "-O3"},
                         {4, "-O3 -funroll-loops"},
                         {5, "-O3 -funroll-loops"},
                         {6, "-O3 -funroll-loops"},
                         {7, "-O3 -funroll-loops"},
                         {8, "-O3 -funroll-loops"},
                         {9,
                          {{"optimise", "-O3 -funroll-loops"},
                           {"arch", "-march=native -mtune=native"},
                           {"lto", GCC_LTO}}}});
    m_debug_c.insert({{0, "-DNDEBUG"},
                      {1, "-g1"},
                      {2, "-g2"},
                      {3, "-g3"},
                      {4, "-g3"},
                      {5, "-g3"},
                      {6, "-g3"},
                      {7, "-g3"},
                      {8, "-g3"},
                      {9, "-g3 -pg -fno-omit-frame-pointer"}});
    m_optimise_l_bin.insert({{0, ""},
                             {1, ""},
                             {2, ""},
                             {3, ""},
                             {4, ""},
                             {5, ""},
                             {6, ""},
                             {7, ""},
                             {8, ""},
                             {9, {{"lto", GCC_LTO}}}});
    m_optimise_l_lib.insert({{0, ""},
                             {1, ""},
                             {2, ""},
                             {3, ""},
                             {4, ""},
                             {5, ""},
                             {6, ""},
                             {7, ""},
                             {8, ""},
                             {9, {{"lto", GCC_LTO}}}});
    m_debug_l_bin.insert(
        {{0, ""}, {1, ""}, {2, ""}, {3, ""}, {4, ""}, {5, ""}, {6, ""}, {7, ""}, {8, ""}, {9, ""}});
    m_debug_l_lib.insert(
        {{0, ""}, {1, ""}, {2, ""}, {3, ""}, {4, ""}, {5, ""}, {6, ""}, {7, ""}, {8, ""}, {9, ""}});
    m_warn_c.insert({{0, "-w"},
                     {1, "-Wall"},
                     {2, "-Wall"},
                     {3, "-Wall"},
                     {4, "-Wall"},
                     {5, "-Wall"},
                     {6, "-Wall"},
                     {7, "-Wall"},
                     {8, "-Wall -Wextra"},
                     {9, "-Wall -Wextra -pedantic -Werror"}});
  }
  virtual ~GccCompiler() {}

  std::string staticLib(std::string const& lib) const override { return "lib" + lib + ".a"; }

  // -l<name> only finds lib<name>.so/.dylib, a shared lib named otherwise (e.g. a
  // python extension module) is linked by path, and so needs a soname on ELF.
  // On Windows -l<name> links the import lib <name>.lib, whatever the dll is named.
  static constexpr std::array<char const*, 2> BY_NAME_EXTS{".so", ".dylib"};
  static bool linkableByName([[maybe_unused]] CompilationInfo const& info) {
#if defined(_WIN32)
    return true;
#else
    return info.lib_prefix == "lib" &&
           std::find(BY_NAME_EXTS.begin(), BY_NAME_EXTS.end(), info.lib_ext) != BY_NAME_EXTS.end();
#endif
  }
  static bool isLibPath(std::string const& lib) {
    return lib.find_first_of("/\\") != std::string::npos;
  }
  static std::string linkArg(std::string const& lib) {
    if (!isLibPath(lib)) return "-l" + lib;
    std::error_code ec;  // its directory is not made yet on dry runs
    return std::filesystem::is_directory(outDir(lib), ec) ? mkn::kul::fsys::mini(lib) : lib;
  }

  ProcessCapture compileSource(CompileDAO_crt const dao) const KTHROW(mkn::kul::Exception) override;

  ProcessCapture buildExecutable(LinkDAO_crt const dao) const KTHROW(mkn::kul::Exception) override;

  ProcessCapture buildLibrary(LinkDAO_crt const dao) const KTHROW(mkn::kul::Exception) override;

  void preCompileHeader(std::vector<std::string> const& incs, std::vector<std::string> const& args,
                        std::string const& in, std::string const& out, bool dryRun = false) const
      KTHROW(mkn::kul::Exception) override {
    if (in.rfind(".") == std::string::npos) KEXCEPT(Exception, "Unknown header type");

    std::string h = in.substr(in.rfind(".") + 1);
    mkn::kul::Process p(commandArgs(executableFor(h)));  // CC / CXX may carry flags
    p.arg("-x").arg(isCSource(h) ? "c-header" : "c++-header").arg(in);
    for (std::string const& s : args) p.arg(s);
    for (std::string const& s : incs) p.arg("-I" + s);
    p.arg("-o").arg(out);
    if (dryRun) return;
    try {
      p.start();
    } catch (mkn::kul::Exception const&) {
      KEXCEPT(Exception, "Failed to pre-compile header");
    }
  }

  // a directory is -I, anything else a file to -include
  std::vector<std::string> includeArgs(std::string const& inc) const override {
    std::error_code ec;
    if (std::filesystem::is_directory(inc, ec)) return {"-I" + inc};
    return {"-include", inc};
  }

  // make format, non system headers (nvcc's toolkit headers among them)
  std::vector<std::string> dependencyArgs(std::string const& file) const override {
    return {"-MMD", "-MF", file};
  }
  std::optional<std::vector<std::string>> dependencies(std::string const& file) const override {
    if (auto const text = lang::dependencies::read(file)) return lang::dependencies::make(*text);
    return std::nullopt;
  }

  CCompiler_Type type() const override { return CCompiler_Type::GCC; }

  // an option for the linker, comma separated as -Wl, takes them
  virtual std::string linkerOption(std::string const& option) const { return "-Wl," + option; }

  // the compile option for CompilationInfo::visibility_hidden
  virtual std::string hiddenVisibility() const { return "-fvisibility=hidden"; }

  // Path entries add their directory, names the directories -l<name> would find them in.
  void rpathing(mkn::kul::Process& p, [[maybe_unused]] std::string const& out,
                std::vector<std::string> const& libs,
                std::vector<std::string> const& libPaths) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::unordered_set<std::string> rpaths;
    for (std::string const& lib : libs) {
      if (isLibPath(lib)) {
        if (fs::is_regular_file(lib, ec))
          rpaths.emplace(fs::path(mkn::kul::fsys::real(lib)).parent_path().string());
        continue;
      }
      for (std::string const& path : libPaths)
        for (auto const* ext : BY_NAME_EXTS)
          if (fs::is_regular_file(fs::path(path) / ("lib" + lib + ext), ec))
            rpaths.emplace(mkn::kul::fsys::real(path));
    }
    for (auto const& rpath : rpaths) {
#if defined(__APPLE__)
      // relative to where out goes, real paths both sides
      auto rel =
          fs::path(rpath).lexically_relative(fs::path(mkn::kul::fsys::real(outDir(out)))).string();
      if (rel == ".") rel.clear();
      p << linkerOption("-rpath," + rpath) << linkerOption("-rpath,@loader_path/" + rel);
#else
      p << linkerOption("-rpath=" + rpath);
#endif
    }
  }

 protected:
  std::string ccBinary() const override { return CC("gcc"); }
  std::string cxxBinary() const override { return CXX("g++"); }
};

class ClangCompiler : public GccCompiler {
 public:
  ClangCompiler(int const& v = 0) : GccCompiler(v) {
    m_optimise_c[9] = {{"optimise", "-O3 -funroll-loops"},
                       {"arch", "-march=native -mtune=native"},
                       {"lto", CLANG_LTO}};
    m_optimise_l_bin[9] = m_optimise_l_lib[9] = {{"lto", CLANG_LTO}};
  }
  CCompiler_Type type() const override { return CCompiler_Type::CLANG; }

  bool namedModules() const override { return true; }
  std::string moduleFile(std::string const& logical) const override {
    std::string f = logical;  // clang's name for a partition's prebuilt module
    std::replace(f.begin(), f.end(), ':', '-');
    return f + ".pcm";
  }
  std::vector<std::string> moduleOutputArgs(std::string const& bmi) const override {
    return {"-fmodule-output=" + bmi};
  }
  std::vector<std::string> prebuiltModulesArgs(std::string const& dir) const override {
    return {"-fprebuilt-module-path=" + dir};
  }
  ProcessCapture scanModules(std::string const& compiler, std::string const& db,
                             std::size_t threads) const KTHROW(mkn::kul::Exception) override;
  // the scanner scanModules runs for a build's compiler string
  static std::string scanDeps(std::string const& compiler);

  // On Windows, clang targets the MSVC ABI: its driver resolves "-lfoo" by
  // searching for "foo.lib" (COFF/MSVC convention), not "libfoo.a" (GNU
  // convention) - so the archive this produces must match that naming.
  std::string staticLib(std::string const& lib) const override {
    if (MKN_KUL_STR(MKN_KUL_OS) == std::string("win")) return lib + ".lib";
    return GccCompiler::staticLib(lib);
  }

 protected:
  std::string ccBinary() const override { return CC("clang"); }
  std::string cxxBinary() const override { return CXX("clang++"); }
};

class IntelCompiler : public GccCompiler {
 public:
  IntelCompiler(int const& v = 0) : GccCompiler(v) {  // no link time optimisation
    m_optimise_c[9] = {{"optimise", "-O3 -funroll-loops"}, {"arch", "-march=native -mtune=native"}};
    m_optimise_l_bin[9] = m_optimise_l_lib[9] = "";
  }
  CCompiler_Type type() const override { return CCompiler_Type::ICC; }

 protected:
  std::string ccBinary() const override { return CC("icc"); }
  std::string cxxBinary() const override { return CXX("icpc"); }
};

}  // namespace mkn::kul::lang::cpp

#endif  // MKN_KUL_LANG_CPP_GCC_HPP
