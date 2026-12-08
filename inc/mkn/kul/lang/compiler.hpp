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
#ifndef MKN_KUL_LANG_COMPILER_HPP
#define MKN_KUL_LANG_COMPILER_HPP

#include "mkn/kul/cli.hpp"
#include "mkn/kul/dao.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/lang/def.hpp"  // IWYU pragma: export
#include "mkn/kul/lang/cpp/compiler/def.hpp"
#include "mkn/kul/proc.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <vector>
#include <exception>
#include <utility>

namespace mkn::kul::lang {

// a compiler / linker string (settings, CC / CXX / LD) as arguments: split as a shell does, but a
//  string that is an existing file whole is that file (C:\llvm\clang++.exe, /opt/my tools/cc)
inline std::vector<std::string> commandArgs(std::string const& s) {
  std::error_code ec;
  if (std::filesystem::is_regular_file(s, ec)) return {s};
  return mkn::kul::cli::asArgs(s);
}

class ProcessCapture : public mkn::kul::ProcessCapture {
 public:
  ProcessCapture() {}
  ProcessCapture(mkn::kul::AProcess& p) : mkn::kul::ProcessCapture(p) {}

  void exception(std::exception_ptr const& e) { ep = e; }
  std::exception_ptr const& exception() const { return ep; }

  void cmd(std::string const& cm) { this->c = cm; }
  std::string const& cmd() const { return c; }

  void file(std::string const& f) { this->f = f; }
  std::string const& file() const { return f; }

 private:
  std::exception_ptr ep;
  std::string c, f;
};

// one compile: env is the context's compile environment, all a compiler reads of it
template <dao::Spec S = dao::val>
struct CompileDAO {
  template <dao::Spec O>
  using with = CompileDAO<O>;

  dao::of<S, CompileEnv> env = {};
  dao::string<S> compiler = {}, in = {}, out = {};
  dao::list<S, std::string> args = {};
  Mode mode = Mode::NONE;
  bool dryRun = false;

  static auto fields(auto& self);
  template <dao::Spec O>
    requires(O.mode != dao::Mode::ref)
  operator CompileDAO<O>() const {
    return dao::as<O>(*this);
  }
  template <dao::Spec O>
  operator CompileDAO<O>() {
    return dao::as<O>(*this);
  }
};
using CompileDAO_crt = CompileDAO<dao::crt>;

template <dao::Spec S = dao::val>
struct LinkDAO {
  template <dao::Spec O>
  using with = LinkDAO<O>;

  dao::of<S, CompileEnv> env = {};
  dao::string<S> linker = {}, linkerEnd = {}, out = {};
  dao::list<S, std::filesystem::path> stars = {};
  dao::list<S, std::string> objects = {}, libs = {}, libPaths = {};
  Mode mode = Mode::NONE;
  bool dryRun = false;

  static auto fields(auto& self);
  template <dao::Spec O>
    requires(O.mode != dao::Mode::ref)
  operator LinkDAO<O>() const {
    return dao::as<O>(*this);
  }
  template <dao::Spec O>
  operator LinkDAO<O>() {
    return dao::as<O>(*this);
  }
};
using LinkDAO_crt = LinkDAO<dao::crt>;

// A named part of a level's flags, e.g. {"lto", "-flto=auto"}, so a build can replace or drop it
//  by name, or a module leave it out of its own command
struct FlagPart {
  std::string name, flags;
};

// A level's flags as named parts, in the order they're joined into a command. A plain string is
//  one unnamed part, named after its kind (optimise / debug / warn) when read from a Compiler.
class Flags {
 public:
  Flags() = default;
  Flags(char const* const flags) : Flags(std::string(flags)) {}
  Flags(std::string flags) {
    if (!flags.empty()) _parts.push_back({"", std::move(flags)});
  }
  Flags(std::initializer_list<FlagPart> parts) : _parts(parts) {}

  std::vector<FlagPart> const& parts() const { return _parts; }

  // replaces the flags of the part called name, appended if there's none, empty flags drop it
  Flags& set(std::string const& name, std::string flags) {
    auto const it =
        std::find_if(_parts.begin(), _parts.end(), [&](auto const& p) { return p.name == name; });
    if (flags.empty()) {
      if (it != _parts.end()) _parts.erase(it);
    } else if (it != _parts.end()) {
      it->flags = std::move(flags);
    } else {
      _parts.push_back({name, std::move(flags)});
    }
    return *this;
  }
  // these flags less the part called name
  MKN_KUL_FN_SIG_RET Flags without(std::string const& name) const {
    return Flags(*this).set(name, "");
  }
  // unnamed parts named name
  MKN_KUL_FN_SIG_RET Flags named(std::string const& name) const {
    Flags f(*this);
    for (auto& p : f._parts)
      if (p.name.empty()) p.name = name;
    return f;
  }
  // the parts' flags, space separated, empty ones skipped
  MKN_KUL_FN_SIG_RET std::string str() const {
    std::string s;
    for (auto const& p : _parts) {
      if (p.flags.empty()) continue;
      if (!s.empty()) s += " ";
      s += p.flags;
    }
    return s;
  }

 private:
  std::vector<FlagPart> _parts;
};

class Compiler {
 public:
  virtual ~Compiler() {}
  virtual bool sourceIsBin() const = 0;

  virtual ProcessCapture compileSource(CompileDAO_crt const dao) const
      KTHROW(mkn::kul::Exception) = 0;

  // the arguments taking inc (a directory, or a file to include), each one argument as it is
  virtual std::vector<std::string> includeArgs(std::string const& inc) const = 0;

  virtual ProcessCapture buildExecutable(LinkDAO_crt const dao) const
      KTHROW(mkn::kul::Exception) = 0;

  virtual ProcessCapture buildLibrary(LinkDAO_crt const dao) const KTHROW(mkn::kul::Exception) = 0;

  // a dependency file: the arguments making a compile write to file the files it read (none: a
  //  compiler without them), and those files read back from it, none if it cannot be read
  virtual std::vector<std::string> dependencyArgs(std::string const& /*file*/) const { return {}; }
  virtual std::optional<std::vector<std::string>> dependencies(std::string const& /*file*/) const {
    return std::nullopt;
  }

  // C++20 named modules: a compiler without them (the default) gives no arguments and no scan;
  //  a build provides each module from one unit, compiled with moduleOutputArgs, before the units
  //  importing it, which find it through prebuiltModulesArgs
  virtual bool namedModules() const { return false; }
  // the built module interface's file name of a module (e.g. "a:b", a partition)
  virtual std::string moduleFile(std::string const& logical) const { return logical; }
  // a unit providing a module: its built module interface written to bmi too
  virtual std::vector<std::string> moduleOutputArgs(std::string const& /*bmi*/) const { return {}; }
  // the built module interfaces in dir, for units importing them
  virtual std::vector<std::string> prebuiltModulesArgs(std::string const& /*dir*/) const {
    return {};
  }
  // P1689 JSON (outs()) of what each unit of the compilation database db provides and requires;
  //  compiler: the build's compiler string, for the scanner of the same toolchain
  virtual ProcessCapture scanModules(std::string const& /*compiler*/, std::string const& /*db*/,
                                     std::size_t /*threads*/) const KTHROW(mkn::kul::Exception) {
    KEXCEPTION("compiler without C++20 named modules");
  }

  virtual void preCompileHeader(std::vector<std::string> const& incs,
                                std::vector<std::string> const& args, std::string const& in,
                                std::string const& out, bool dryRun = false) const
      KTHROW(mkn::kul::Exception) = 0;

  // a level's flags in parts, unnamed parts named after their kind
  Flags compilerDebugFlags(uint8_t const& key) const { return at(m_debug_c, key, "debug"); }
  Flags compilerOptimizationFlags(uint8_t const& key) const {
    return at(m_optimise_c, key, "optimise");
  }
  Flags compilerWarningFlags(uint8_t const& key) const { return at(m_warn_c, key, "warn"); }
  Flags linkerDebugBinFlags(uint8_t const& key) const { return at(m_debug_l_bin, key, "debug"); }
  Flags linkerDebugLibFlags(uint8_t const& key) const { return at(m_debug_l_lib, key, "debug"); }
  Flags linkerOptimizationBinFlags(uint8_t const& key) const {
    return at(m_optimise_l_bin, key, "optimise");
  }
  Flags linkerOptimizationLibFlags(uint8_t const& key) const {
    return at(m_optimise_l_lib, key, "optimise");
  }

  // the same, joined
  std::string compilerDebug(uint8_t const& key) const { return compilerDebugFlags(key).str(); }
  std::string compilerOptimization(uint8_t const& key) const {
    return compilerOptimizationFlags(key).str();
  }
  std::string compilerWarning(uint8_t const& key) const { return compilerWarningFlags(key).str(); }
  std::string linkerDebugBin(uint8_t const& key) const { return linkerDebugBinFlags(key).str(); }
  std::string linkerDebugLib(uint8_t const& key) const { return linkerDebugLibFlags(key).str(); }
  std::string linkerOptimizationBin(uint8_t const& key) const {
    return linkerOptimizationBinFlags(key).str();
  }
  std::string linkerOptimizationLib(uint8_t const& key) const {
    return linkerOptimizationLibFlags(key).str();
  }

 protected:
  Compiler(int const& v) : version(v) {}
  int const version;
  std::unordered_map<uint8_t, Flags> m_optimise_c, m_optimise_l_bin, m_optimise_l_lib, m_debug_c,
      m_debug_l_bin, m_debug_l_lib, m_warn_c;

 private:
  static Flags at(std::unordered_map<uint8_t, Flags> const& map, uint8_t const key,
                  std::string const& kind) {
    auto const it = map.find(key);
    return it == map.end() ? Flags{} : it->second.named(kind);
  }
};

}  // namespace mkn::kul::lang

template <mkn::kul::dao::Spec S>
auto mkn::kul::lang::CompileDAO<S>::fields(auto& self) {
  return std::tuple{dao::kv{"env", self.env},      dao::kv{"compiler", self.compiler},
                    dao::kv{"in", self.in},        dao::kv{"out", self.out},
                    dao::kv{"args", self.args},    dao::kv{"mode", self.mode},
                    dao::kv{"dryRun", self.dryRun}};
}

template <mkn::kul::dao::Spec S>
auto mkn::kul::lang::LinkDAO<S>::fields(auto& self) {
  return std::tuple{dao::kv{"env", self.env},
                    dao::kv{"linker", self.linker},
                    dao::kv{"linkerEnd", self.linkerEnd},
                    dao::kv{"out", self.out},
                    dao::kv{"stars", self.stars},
                    dao::kv{"objects", self.objects},
                    dao::kv{"libs", self.libs},
                    dao::kv{"libPaths", self.libPaths},
                    dao::kv{"mode", self.mode},
                    dao::kv{"dryRun", self.dryRun}};
}

#endif  // MKN_KUL_LANG_COMPILER_HPP
