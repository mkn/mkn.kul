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
#ifndef MKN_KUL_YAML_QUERY_HPP_
#define MKN_KUL_YAML_QUERY_HPP_

// Walks and queries over YAML nodes, yielded one at a time (Generator): nothing is kept unless the
//  caller collects it. A walk or a query yields nodes, steps pick keys and split values, sinks
//  take the first or collect. Values keep where they came from (Found::origin), so the caller
//  converts them in that context. Its own header: coroutines are kept out of yaml.hpp.

#include "mkn/kul/cli.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/generator.hpp"
#include "mkn/kul/string.hpp"
#include "mkn/kul/yaml.hpp"
#include "yaml-cpp/yaml.h"

#include <algorithm>
#include <charconv>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace mkn::kul::yaml {

// a value and where it came from: what the caller resolves it against
template <typename Origin = std::monostate, typename Value = YAML::Node>
struct Found {
  Value value;
  Origin origin{};
};

// the maps of nodes linked from the one named start: link(map) names the next, empty at the end.
//  nodes: a YAML sequence or any range of nodes (e.g. a file's root and its profiles). Throws
//  Exception for a name not in nodes and for a cycle
template <typename Nodes>
Generator<YAML::Node> chain(Nodes nodes, std::string const start, std::string const name_key,
                            std::function<std::string(YAML::Node const&)> const link);
// single pass nodes (a Generator): buffered, each link is searched from the first node
template <typename Nodes>
  requires(std::ranges::input_range<Nodes> and not std::ranges::forward_range<Nodes>)
Generator<YAML::Node> chain(Nodes nodes, std::string const start, std::string const name_key,
                            std::function<std::string(YAML::Node const&)> const link);
// link: the scalar of link_key, if any
template <typename Nodes>
Generator<YAML::Node> chain(Nodes nodes, std::string const start,
                            std::string const name_key = "name",
                            std::string const link_key = "parent");

// the nodes path names under root: keys separated by '.', `*` every child, `[i]` a sequence's
//  i'th, `[key=value]` a sequence's maps whose key is value; `\` escapes . [ ] = \ in keys
//  e.g. "profile[name=test].inc", "property.mkn\.kul\.version", "profile.*.name"
Generator<YAML::Node> query(YAML::Node const root, std::string const path);

// steps
template <typename Origin>
struct From {  // nodes -> Found with origin
  Origin origin{};
};
struct Extract {  // each value's key, where it has one
  std::string key;
};
struct Lines {};  // a scalar's lines, a sequence's scalars' lines: as strings
struct Args {};   // strings split as command line arguments (cli::asArgs)
struct Entry {    // a map's key and its value
  std::string key;
  YAML::Node value;

  // the same key of the same node (YAML::Node::is): Unique's comparison
  friend bool operator==(Entry const& a, Entry const& b) {
    return a.key == b.key && a.value.is(b.value);
  }
};
struct Entries {};  // a map's entries, in order
template <typename Pred>
struct When {  // the entries whose key pred(key) takes, e.g. those for this build
  Pred pred;
};
struct Values {};  // the entries' values

// sinks
struct First {};    // the first value, if any: the walk stops there
struct Collect {};  // every value
struct Unique {};   // every value once, in order: by Found::value for Found

template <typename Origin>
Generator<Found<Origin>> operator|(Generator<YAML::Node> nodes, From<Origin> from);
Generator<Found<>> operator|(Generator<YAML::Node> nodes, Extract ex);
template <typename Origin>
Generator<Found<Origin>> operator|(Generator<Found<Origin>> found, Extract ex);
template <typename Origin>
Generator<Found<Origin, std::string>> operator|(Generator<Found<Origin>> found, Lines);
template <typename Origin>
Generator<Found<Origin, std::string>> operator|(Generator<Found<Origin, std::string>> found, Args);
template <typename Origin>
Generator<Found<Origin, Entry>> operator|(Generator<Found<Origin>> found, Entries);
template <typename Origin, typename Pred>
Generator<Found<Origin, Entry>> operator|(Generator<Found<Origin, Entry>> entries, When<Pred> when);
template <typename Origin>
Generator<Found<Origin>> operator|(Generator<Found<Origin, Entry>> entries, Values);

template <typename T>
std::optional<T> operator|(Generator<T> values, First);
template <typename T>
std::vector<T> operator|(Generator<T> values, Collect);
template <typename T>
std::vector<T> operator|(Generator<T> values, Unique);

}  // namespace mkn::kul::yaml

namespace mkn::kul::yaml::detail {

struct Segment {
  enum class Kind : std::uint8_t { key, any, index, filter } kind = Kind::key;
  std::string key{}, value{};
  std::size_t index = 0;
};

std::vector<Segment> parse_path(std::string_view const path);
Generator<YAML::Node> query(YAML::Node const node, std::vector<Segment> const& segments,
                            std::size_t const i);
template <typename T>
auto const& unique_key(T const& t);  // a Found's value, else itself
template <typename T>
  requires requires(T const& t) { t.value; }
auto const& unique_key(T const& t);

}  // namespace mkn::kul::yaml::detail

template <typename Nodes>
auto mkn::kul::yaml::chain(Nodes nodes, std::string const start, std::string const name_key,
                           std::function<std::string(YAML::Node const&)> const link)
    -> Generator<YAML::Node> {
  std::unordered_set<std::string> seen;
  for (auto name = start; !name.empty();) {
    if (!seen.insert(name).second) KEXCEPT(Exception, "yaml chain: cycle at " + name);
    std::optional<YAML::Node> found;
    for (auto const& n : nodes)
      if (n.IsMap() && n[name_key] && n[name_key].Scalar() == name) {
        found.emplace(n);  // emplace, never assign: a Node's operator= writes into the tree
        break;
      }
    if (!found) KEXCEPT(Exception, "yaml chain: not found " + name);
    co_yield *found;
    name = link(*found);
  }
}

template <typename Nodes>
  requires(std::ranges::input_range<Nodes> and not std::ranges::forward_range<Nodes>)
auto mkn::kul::yaml::chain(Nodes nodes, std::string const start, std::string const name_key,
                           std::function<std::string(YAML::Node const&)> const link)
    -> Generator<YAML::Node> {
  if (start.empty()) co_return;  // nothing followed: the source not read
  std::vector<YAML::Node> buffer;
  for (auto const& n : nodes) buffer.push_back(n);
  for (auto const& n : chain(std::move(buffer), start, name_key, link)) co_yield n;
}

template <typename Nodes>
auto mkn::kul::yaml::chain(Nodes nodes, std::string const start, std::string const name_key,
                           std::string const link_key) -> Generator<YAML::Node> {
  return chain(std::move(nodes), start, name_key, [link_key](YAML::Node const& n) {
    return n[link_key] ? n[link_key].Scalar() : std::string{};
  });
}

inline auto mkn::kul::yaml::query(YAML::Node const root, std::string const path)
    -> Generator<YAML::Node> {
  auto const segments = detail::parse_path(path);  // in this frame: outlives the nested walks
  for (auto const& n : detail::query(root, segments, 0)) co_yield n;
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<YAML::Node> nodes, From<Origin> const from)
    -> Generator<Found<Origin>> {
  for (auto const& n : nodes) co_yield Found<Origin>{n, from.origin};
}

inline auto mkn::kul::yaml::operator|(Generator<YAML::Node> nodes, Extract const ex)
    -> Generator<Found<>> {
  for (auto const& n : nodes)
    if (n.IsMap() && n[ex.key]) co_yield Found<>{n[ex.key]};
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<Found<Origin>> found, Extract const ex)
    -> Generator<Found<Origin>> {
  for (auto const& f : found)
    if (f.value.IsMap() && f.value[ex.key]) co_yield Found<Origin>{f.value[ex.key], f.origin};
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<Found<Origin>> found, Lines)
    -> Generator<Found<Origin, std::string>> {
  // mkn::kul::String: yaml::String (yaml.hpp) hides it in this namespace
  for (auto const& f : found) {
    if (f.value.IsScalar())
      for (auto const& l : mkn::kul::String::LINES(f.value.Scalar()))
        co_yield Found<Origin, std::string>{l, f.origin};
    if (f.value.IsSequence())
      for (auto const& e : f.value)
        if (e.IsScalar())
          for (auto const& l : mkn::kul::String::LINES(e.Scalar()))
            co_yield Found<Origin, std::string>{l, f.origin};
  }
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<Found<Origin, std::string>> found, Args)
    -> Generator<Found<Origin, std::string>> {
  for (auto const& f : found)
    for (auto const& a : cli::asArgs(f.value)) co_yield Found<Origin, std::string>{a, f.origin};
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<Found<Origin>> found, Entries)
    -> Generator<Found<Origin, Entry>> {
  for (auto const& f : found)
    if (f.value.IsMap())
      for (auto const& kv : f.value)
        co_yield Found<Origin, Entry>{Entry{kv.first.Scalar(), kv.second}, f.origin};
}

template <typename Origin, typename Pred>
auto mkn::kul::yaml::operator|(Generator<Found<Origin, Entry>> entries, When<Pred> when)
    -> Generator<Found<Origin, Entry>> {
  for (auto const& e : entries)
    if (when.pred(e.value.key)) co_yield e;
}

template <typename Origin>
auto mkn::kul::yaml::operator|(Generator<Found<Origin, Entry>> entries, Values)
    -> Generator<Found<Origin>> {
  for (auto const& e : entries) co_yield Found<Origin>{e.value.value, e.origin};
}

template <typename T>
auto mkn::kul::yaml::operator|(Generator<T> values, First) -> std::optional<T> {
  for (auto const& v : values) return v;
  return std::nullopt;
}

template <typename T>
auto mkn::kul::yaml::operator|(Generator<T> values, Collect) -> std::vector<T> {
  std::vector<T> out;
  for (auto const& v : values) out.push_back(v);
  return out;
}

template <typename T>
auto mkn::kul::yaml::operator|(Generator<T> values, Unique) -> std::vector<T> {
  std::vector<T> out;
  for (auto const& v : values)
    if (std::none_of(out.begin(), out.end(),
                     [&](auto const& o) { return detail::unique_key(o) == detail::unique_key(v); }))
      out.push_back(v);
  return out;
}

inline auto mkn::kul::yaml::detail::parse_path(std::string_view const path)
    -> std::vector<Segment> {
  std::vector<Segment> segments;
  std::string token;
  bool in_bracket = false, any_token = false;
  std::size_t eq = std::string::npos;  // the bracket's first unescaped '=', in token
  auto const end_key = [&] {
    if (!any_token) return;
    if (token == "*")
      segments.push_back({Segment::Kind::any});
    else
      segments.push_back({Segment::Kind::key, token});
    token.clear();
    any_token = false;
  };
  auto const end_bracket = [&] {
    if (eq != std::string::npos)
      segments.push_back({Segment::Kind::filter, token.substr(0, eq), token.substr(eq + 1)});
    else {
      std::size_t index = 0;
      auto const [end, ec] = std::from_chars(token.data(), token.data() + token.size(), index);
      if (token.empty() or ec != std::errc{} or end != token.data() + token.size())
        KEXCEPT(Exception, "yaml query: not an index or key=value: [" + token + "]");
      segments.push_back({Segment::Kind::index, {}, {}, index});
    }
    token.clear();
    any_token = false;
    eq = std::string::npos;
  };
  for (std::size_t i = 0; i < path.size(); ++i) {
    auto const c = path[i];
    if (c == '\\') {
      if (++i == path.size())
        KEXCEPT(Exception, "yaml query: escape at the end: " + std::string{path});
      token += path[i];
      any_token = true;
    } else if (in_bracket) {
      if (c == ']')
        in_bracket = false, end_bracket();
      else {
        if (c == '=' and eq == std::string::npos) eq = token.size();
        token += c;
      }
    } else if (c == '.')
      end_key();
    else if (c == '[')
      end_key(), in_bracket = true;
    else if (c == ']')
      KEXCEPT(Exception, "yaml query: ] without [: " + std::string{path});
    else
      token += c, any_token = true;
  }
  if (in_bracket) KEXCEPT(Exception, "yaml query: missing ]: " + std::string{path});
  end_key();
  return segments;
}

inline auto mkn::kul::yaml::detail::query(YAML::Node const node,
                                          std::vector<Segment> const& segments, std::size_t const i)
    -> Generator<YAML::Node> {
  if (i == segments.size()) {
    co_yield node;
    co_return;
  }
  auto const& s = segments[i];
  switch (s.kind) {
    case Segment::Kind::key:
      if (node.IsMap() && node[s.key])
        for (auto const& n : query(node[s.key], segments, i + 1)) co_yield n;
      break;
    case Segment::Kind::any:
      if (node.IsMap())
        for (auto const& kv : node)
          for (auto const& n : query(kv.second, segments, i + 1)) co_yield n;
      if (node.IsSequence())
        for (auto const& e : node)
          for (auto const& n : query(e, segments, i + 1)) co_yield n;
      break;
    case Segment::Kind::index:
      if (node.IsSequence() && s.index < node.size())
        for (auto const& n : query(node[s.index], segments, i + 1)) co_yield n;
      break;
    case Segment::Kind::filter:
      if (node.IsSequence())
        for (auto const& e : node)
          if (e.IsMap() && e[s.key] && e[s.key].IsScalar() && e[s.key].Scalar() == s.value)
            for (auto const& n : query(e, segments, i + 1)) co_yield n;
      break;
  }
}

template <typename T>
auto const& mkn::kul::yaml::detail::unique_key(T const& t) {
  return t;
}

template <typename T>
  requires requires(T const& t) { t.value; }
auto const& mkn::kul::yaml::detail::unique_key(T const& t) {
  return t.value;
}

#endif  // MKN_KUL_YAML_QUERY_HPP_
