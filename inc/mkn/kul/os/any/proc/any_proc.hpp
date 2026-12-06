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
// IWYU pragma: private, include "mkn/kul/proc.hpp"
// IWYU pragma: friend ".*mkn/kul/os/.*"

#ifndef MKN_KUL_OS_ANY_PROC_ANY_PROC_HPP_
#define MKN_KUL_OS_ANY_PROC_ANY_PROC_HPP_

#include "mkn/kul/os.hpp"
#include "mkn/kul/cli.hpp"
#include "mkn/kul/env.hpp"
#include "mkn/kul/log.hpp"
#include "mkn/kul/map.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/os/any/proc/def.hpp"  // IWYU pragma: export
#include "mkn/kul/defs.hpp"

#include <concepts>
#include <filesystem>
#include <cstdint>
#include <cstdio>
#include <ranges>
#include <string>
#include <string_view>
#include <functional>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mkn::kul::proc {

class Call {
 private:
  std::string cwd;
  std::string const d;
  std::string const& s;
  mkn::kul::hash::map::S2S oldEvs;
  void setCWD() {
    if (d.size()) {
      cwd = mkn::kul::env::CWD();
      if (!mkn::kul::env::CWD(d)) KEXCEPTION("FAILED TO SET DIRECTORY: " + d);
    }
  }

 public:
  ~Call() {
    if (d.size()) mkn::kul::env::CWD(cwd);
    for (auto const& oldEv : oldEvs) mkn::kul::env::SET(oldEv.first.c_str(), oldEv.second.c_str());
  }
  Call(std::string const& _s, std::string const& _d = "") : d(_d), s(_s) { setCWD(); }
  Call(std::string const& _s, mkn::kul::hash::map::S2S const& evs, std::string const& _d = "")
      : d(_d), s(_s) {
    setCWD();
    for (auto const& ev : evs) {
      std::string const& v = mkn::kul::env::GET(ev.first.c_str());
      if (v.size()) oldEvs.insert(ev.first, v);
      mkn::kul::env::SET(ev.first.c_str(), ev.second.c_str());
    }
  }
  int run() { return s.size() ? mkn::kul::os::exec(s) : 1; }
};

}  // namespace mkn::kul::proc

namespace mkn::kul::proc {

// argv as one Windows command line, quoted as the C runtime (CommandLineToArgvW) splits it back:
//  backslashes are literal unless they precede a quote
inline std::string command_line(std::vector<std::string> const& argv) {
  std::string line;
  for (auto const& a : argv) {
    if (!line.empty()) line += ' ';
    if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos) {
      line += a;
      continue;
    }
    line += '"';
    std::size_t slashes = 0;
    for (char const c : a) {
      if (c == '\\') {
        ++slashes;
        continue;
      }
      line.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
      slashes = 0;
      line += c;
    }
    line.append(slashes * 2, '\\');
    line += '"';
  }
  return line;
}

}  // namespace mkn::kul::proc

namespace mkn::kul {

// a process's argv as a container (std::array when its size is known at the call, else e.g. a
//  std::vector): each element one argument as it is, unlike a command string, split as a shell
//  would. A std::filesystem::path is a range of its components: a command, not an argv
template <typename R>
concept ProcessArgv =
    std::ranges::input_range<R const> && !std::convertible_to<R const&, std::string_view> &&
    !std::same_as<R, std::filesystem::path> &&
    std::constructible_from<std::string, std::ranges::range_reference_t<R const>>;

class AProcess {
 private:
  bool f = 0, s = 0;
  bool const wfe = 1;
  int32_t pec = -1, pi = 0;
  std::string const d;
  std::function<void(std::string const&)> e, o;
  std::vector<std::string> argv;
  mkn::kul::hash::map::S2S evs;
  bool const listed = false;  // argv given as a container: run as it is, never split again
  friend std::ostream& operator<<(std::ostream&, AProcess const&);

 protected:
  AProcess(std::string const& cmd, bool const& _wfe) : wfe(_wfe) { argv.push_back(cmd); }
  AProcess(std::string const& cmd, std::string const& _d, bool const& _wfe) : wfe(_wfe), d(_d) {
    argv.push_back(cmd);
  }
  template <ProcessArgv R>
  AProcess(R const& _argv, std::string const& _d, bool const& _wfe)
      : wfe(_wfe), d(_d), listed(true) {
    for (auto const& a : _argv) argv.emplace_back(a);
    if (argv.empty()) KEXCEPTION("Process: an empty argv");
  }
  bool isListed() const { return listed; }
  virtual ~AProcess() {}

  std::string const& directory() const { return d; }
  void setFinished() { f = 1; }
  virtual bool kill(int16_t k = 6) = 0;
  virtual void preStart() {}
  virtual void finish() {}
  virtual void tearDown() {}
  virtual void run() KTHROW(mkn::kul::Exception) = 0;
  bool waitForExit() const { return wfe; }
  void pid(int32_t const& _pi) { this->pi = _pi; }

  std::vector<std::string> const& args() const { return argv; }
  mkn::kul::hash::map::S2S const& vars() const { return evs; }
  virtual void out(std::string const& _s) {
    if (this->o)
      this->o(_s);
    else
      std::fwrite(_s.data(), 1, _s.size(), stdout);  // its bytes, NULs too
  }
  virtual void err(std::string const& _s) {
    if (this->e)
      this->e(_s);
    else
      std::fwrite(_s.data(), 1, _s.size(), stderr);
  }
  void error(int16_t const& line, std::string const& _s) KTHROW(mkn::kul::Exception) {
    tearDown();
    throw Exception("mkn/kul/proc.hpp", line, _s);
  }
  void exitCode(int32_t const& _e) { pec = _e; }

 public:
  template <class T>
  AProcess& arg(T const& a) {
    std::stringstream ss;
    ss << a;
    if (ss.str().size()) argv.push_back(ss.str());
    return *this;
  }
  AProcess& arg(std::string const& a) {
    argv.push_back(a);
    return *this;
  }
  AProcess& args(std::string const& a) {
    if (a.size())
      for (auto const& c : mkn::kul::cli::asArgs(a)) argv.push_back(c);
    return *this;
  }
  AProcess& var(std::string const& n, std::string const& v) {
    evs[n] = v;
    return *this;
  }
  AProcess& set(std::vector<mkn::kul::env::Var> const& in) {
    for (auto const& ev : in) evs[ev.name()] = ev.toString();
    return *this;
  }

  virtual inline void start() KTHROW(mkn::kul::Exception);
  virtual inline std::string toString() const;

  int32_t const& pid() const { return pi; }
  bool started() const { return pi > 0; }
  bool finished() const { return f; }
  int32_t const& exitCode() { return pec; }
  AProcess& operator<<(std::string const& _s) {
    arg(_s);
    return *this;
  }
  void setOut(std::function<void(std::string const&)> _o) { this->o = _o; }
  void setErr(std::function<void(std::string const&)> _e) { this->e = _e; }
};

inline std::ostream& operator<<(std::ostream& s, AProcess const& p) { return s << p.toString(); }

class ProcessCapture {
 public:
  ProcessCapture() {}
  ProcessCapture(AProcess& p) { setProcess(p); }
  ProcessCapture(ProcessCapture const& pc) : so(pc.so.str()), se(pc.se.str()) {}

  virtual ~ProcessCapture() {}

  std::string const outs() const { return so.str(); }
  std::string const errs() const { return se.str(); }

  void setProcess(AProcess& p) {
    p.setOut(std::bind(&ProcessCapture::out, std::ref(*this), std::placeholders::_1));
    p.setErr(std::bind(&ProcessCapture::err, std::ref(*this), std::placeholders::_1));
  }

 protected:
  virtual void out(std::string const& s) { so << s; }
  virtual void err(std::string const& s) { se << s; }

 private:
  std::stringstream so, se;
};

inline void AProcess::start() KTHROW(mkn::kul::Exception) {
  if (this->s) KEXCEPT(mkn::kul::proc::Exception, "Process is already started");
  this->s = true;
  if (this->o || this->e || listed) {  // the shell's system() would split a listed argv again
    this->run();
    if (!this->waitForExit()) return;  // no exit code until the child is waited for
  } else
    pec = proc::Call(toString(), evs, d).run();
  if (pec != 0)
    mkn::kul::LogMan::INSTANCE().err()
        ? throw proc::ExitException(
              __FILE__, __LINE__, pec,
              "Process exit code: " + std::to_string(pec) + mkn::kul::os::EOL() + toString())
        : throw proc::ExitException(__FILE__, __LINE__, pec,
                                    "Process exit code: " + std::to_string(pec));
}

// a listed argv quoted as a POSIX shell reads it back, e.g. for a compilation database
inline std::string AProcess::toString() const {
  std::string _s;
  for (std::string const& a : args()) {
    bool const plain = !listed || (!a.empty() && a.find_first_of(" \t\n'\"\\$`*?[]{}()<>|&;#~!") ==
                                                     std::string::npos);
    if (plain)
      _s += a;
    else {
      _s += '\'';
      for (char const c : a) _s += c == '\'' ? std::string("'\\''") : std::string(1, c);
      _s += '\'';
    }
    _s += " ";
  }
  _s.pop_back();
  return _s;
}

}  // namespace mkn::kul

#endif /* MKN_KUL_OS_ANY_PROC_ANY_PROC_HPP_ */
