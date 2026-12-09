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
#ifndef MKN_KUL_DAO_CLI_HPP_
#define MKN_KUL_DAO_CLI_HPP_

// A DAO filled from a command line: its options() list each option's spelling beside its member,
//  the member's type its kind. Bare words are commands (any order), words starting with '-'
//  options, those after "--" the rest. Short options cluster (-dtKa x). An optional value takes the
//  rest of its cluster or the next word only if that is a value of its type (-O2, -t 8; not the
//  "Ka" of -tKa), a string one only a next word that is no option and no command; a required value
//  takes the rest of its cluster or the next word; "-x=v" and "--name=v" always give a value.

#include "mkn/kul/dao.hpp"
#include "mkn/kul/except.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace mkn::kul::dao::cli {

// a flag counted, e.g. -vv
struct count {
  std::size_t times = 0;
};

// an optional value: given, with or without one
template <typename T>
struct maybe {
  bool given = false;
  std::optional<T> value = {};
};

// an option: -flag (0 for none) and --name beside its member: bool a flag, count a counted one,
//  std::optional<T> a required value, maybe<T> an optional one; most: the times it may be given
template <typename T>
struct opt {
  char flag;
  char const* name;
  T& value;
  char const* help = "";
  std::size_t most = 1;
};

// the commands: an enum named in dao::names<E>, in the order given
template <typename E>
struct commands {
  std::vector<E>& value;
};

// the words after "--"
struct rest {
  std::vector<std::string>& value;
};

// D from argv[1, argc) or words: D::options(self) a tuple of opt, commands and rest
template <typename D>
D parse(int const argc, char const* const* const argv);
template <typename D>
D parse(std::vector<std::string> const& words);

}  // namespace mkn::kul::dao::cli

namespace mkn::kul::dao::cli::detail {

enum class Took : std::uint8_t { nothing, rest, next };  // what a value took beyond its option

struct Given {
  std::vector<std::string> const& words;
  std::size_t& at;                      // the word being read, moved on when a value is the next
  std::optional<std::string> attached;  // after '=', or the rest of a short option's cluster
  bool assigned;                        // attached after '=': a value whatever its option
  std::string spelled;                  // for errors
  std::function<bool(std::string const&)> is_command;
};

Took set(bool& value, Given const& g);
Took set(count& value, Given const& g);
template <typename T>
Took set(std::optional<T>& value, Given const& g);
template <typename T>
Took set(maybe<T>& value, Given const& g);
Took set(maybe<std::string>& value, Given const& g);

template <typename T>
bool parses(std::string const& s);  // s reads as a T

template <typename T>
bool is_command(opt<T> const&, std::string const&);
template <typename E>
bool is_command(commands<E> const& c, std::string const& word);
bool is_command(rest const&, std::string const&);

template <typename T>
bool add_command(opt<T>&, std::string const&);
template <typename E>
bool add_command(commands<E>& c, std::string const& word);
bool add_command(rest&, std::string const&);

template <typename T>
void add_rest(opt<T>&, std::vector<std::string> const&);
template <typename E>
void add_rest(commands<E>&, std::vector<std::string> const&);
void add_rest(rest& r, std::vector<std::string> const& words);

// the option matching, given its value; false: none matches
template <typename T>
bool give(opt<T>& o, std::size_t& times, auto const& matches, Given const& g, Took& took);
template <typename E>
bool give(commands<E>&, std::size_t&, auto const&, Given const&, Took&);
bool give(rest&, std::size_t&, auto const&, Given const&, Took&);

}  // namespace mkn::kul::dao::cli::detail

template <typename D>
auto mkn::kul::dao::cli::parse(int const argc, char const* const* const argv) -> D {
  std::vector<std::string> words;
  for (int i = 1; i < argc; ++i) words.emplace_back(argv[i]);
  return parse<D>(words);
}

template <typename D>
auto mkn::kul::dao::cli::parse(std::vector<std::string> const& words) -> D {
  D d{};
  auto options = D::options(d);
  std::vector<std::size_t> times(std::tuple_size_v<decltype(options)>, 0);
  auto const each = [&](auto const& fn) {
    std::size_t i = 0;
    std::apply([&](auto&... o) { (fn(o, times[i++]), ...); }, options);
  };
  auto const is_command = [&](std::string const& word) {
    bool yes = false;
    each([&](auto& o, auto&) { yes = yes || detail::is_command(o, word); });
    return yes;
  };
  // the option matching, given its value: what its value took
  auto const give = [&](auto const& matches, detail::Given const& g) {
    bool found = false;
    auto took = detail::Took::nothing;
    each([&](auto& o, auto& t) { found = found || detail::give(o, t, matches, g, took); });
    if (!found) KEXCEPT(dao::Exception, "unknown argument " + g.spelled);
    return took;
  };

  for (std::size_t at = 0; at < words.size(); ++at) {
    auto const& w = words[at];
    if (w == "--") {
      std::vector<std::string> const after(words.begin() + static_cast<std::ptrdiff_t>(at) + 1,
                                           words.end());
      each([&](auto& o, auto&) { detail::add_rest(o, after); });
      break;
    }
    if (w.size() > 2 && w.starts_with("--")) {  // --name, --name=value
      auto const eq = w.find('=');
      auto const name = w.substr(2, eq == std::string::npos ? std::string::npos : eq - 2);
      std::optional<std::string> attached;
      if (eq != std::string::npos) attached = w.substr(eq + 1);
      give([&](auto const& o) { return name == o.name; },
           {words, at, attached, attached.has_value(), "--" + name, is_command});
      continue;
    }
    if (w.size() > 1 && w[0] == '-') {  // -x, -x=value, a cluster: -dtKa, -O2
      for (std::size_t c = 1; c < w.size(); ++c) {
        std::optional<std::string> attached;
        bool const assigned = c + 1 < w.size() && w[c + 1] == '=';
        if (c + 1 < w.size()) attached = w.substr(c + (assigned ? 2 : 1));
        auto const took =
            give([&](auto const& o) { return o.flag == w[c]; },
                 {words, at, attached, assigned, "-" + std::string(1, w[c]), is_command});
        if (took != detail::Took::nothing) break;  // the rest was its value, or none was left
      }
      continue;
    }
    bool known = false;
    each([&](auto& o, auto&) { known = known || detail::add_command(o, w); });
    if (!known) KEXCEPT(dao::Exception, "unknown command " + w);
  }
  return d;
}

inline auto mkn::kul::dao::cli::detail::set(bool& value, Given const& g) -> Took {
  if (g.assigned) KEXCEPT(dao::Exception, g.spelled + " takes no value");
  value = true;
  return Took::nothing;
}

inline auto mkn::kul::dao::cli::detail::set(count& value, Given const& g) -> Took {
  if (g.assigned) KEXCEPT(dao::Exception, g.spelled + " takes no value");
  ++value.times;
  return Took::nothing;
}

template <typename T>
auto mkn::kul::dao::cli::detail::set(std::optional<T>& value, Given const& g) -> Took {
  if (g.attached) {
    dao::parse(*g.attached, value.emplace(), g.spelled);
    return Took::rest;
  }
  if (g.at + 1 >= g.words.size()) KEXCEPT(dao::Exception, "value expected for " + g.spelled);
  dao::parse(g.words[++g.at], value.emplace(), g.spelled);
  return Took::next;
}

template <typename T>
auto mkn::kul::dao::cli::detail::set(maybe<T>& value, Given const& g) -> Took {
  value.given = true;
  if (g.attached && (g.assigned || parses<T>(*g.attached))) {
    dao::parse(*g.attached, value.value.emplace(), g.spelled);
    return Took::rest;
  }
  if (!g.attached && g.at + 1 < g.words.size() && parses<T>(g.words[g.at + 1])) {
    dao::parse(g.words[++g.at], value.value.emplace(), g.spelled);
    return Took::next;
  }
  return Took::nothing;
}

inline auto mkn::kul::dao::cli::detail::set(maybe<std::string>& value, Given const& g) -> Took {
  value.given = true;
  if (g.assigned) {  // never a cluster's rest: -dtKa is d, t, K, a
    value.value = *g.attached;
    return Took::rest;
  }
  if (!g.attached && g.at + 1 < g.words.size()) {
    auto const& next = g.words[g.at + 1];
    if ((next.empty() || next[0] != '-') && !g.is_command(next)) {
      value.value = g.words[++g.at];
      return Took::next;
    }
  }
  return Took::nothing;
}

template <typename T>
bool mkn::kul::dao::cli::detail::parses(std::string const& s) {
  if (s.empty()) return false;
  try {
    T t{};
    dao::parse(s, t, s);
    return true;
  } catch (dao::Exception const&) {
    return false;
  }
}

template <typename T>
bool mkn::kul::dao::cli::detail::is_command(opt<T> const&, std::string const&) {
  return false;
}

template <typename E>
bool mkn::kul::dao::cli::detail::is_command(commands<E> const&, std::string const& word) {
  return std::any_of(std::begin(names<E>::of), std::end(names<E>::of),
                     [&](auto const* name) { return word == name; });
}

inline bool mkn::kul::dao::cli::detail::is_command(rest const&, std::string const&) {
  return false;
}

template <typename T>
bool mkn::kul::dao::cli::detail::add_command(opt<T>&, std::string const&) {
  return false;
}

template <typename E>
bool mkn::kul::dao::cli::detail::add_command(commands<E>& c, std::string const& word) {
  if (!is_command(c, word)) return false;
  dao::parse(word, c.value.emplace_back(), word);
  return true;
}

inline bool mkn::kul::dao::cli::detail::add_command(rest&, std::string const&) { return false; }

template <typename T>
void mkn::kul::dao::cli::detail::add_rest(opt<T>&, std::vector<std::string> const&) {}

template <typename E>
void mkn::kul::dao::cli::detail::add_rest(commands<E>&, std::vector<std::string> const&) {}

inline void mkn::kul::dao::cli::detail::add_rest(rest& r, std::vector<std::string> const& words) {
  r.value = words;
}

template <typename T>
bool mkn::kul::dao::cli::detail::give(opt<T>& o, std::size_t& times, auto const& matches,
                                      Given const& g, Took& took) {
  if (!matches(o)) return false;
  if (++times > o.most)
    KEXCEPT(dao::Exception, "argument " + g.spelled + " given " + std::to_string(times) +
                                " times, at most " + std::to_string(o.most));
  took = set(o.value, g);
  return true;
}

template <typename E>
bool mkn::kul::dao::cli::detail::give(commands<E>&, std::size_t&, auto const&, Given const&,
                                      Took&) {
  return false;
}

inline bool mkn::kul::dao::cli::detail::give(rest&, std::size_t&, auto const&, Given const&,
                                             Took&) {
  return false;
}

#endif  // MKN_KUL_DAO_CLI_HPP_
