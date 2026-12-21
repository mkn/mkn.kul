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
#ifndef MKN_KUL_DAO_YAML_HPP_
#define MKN_KUL_DAO_YAML_HPP_

// A DAO read from a YAML node: its fields() are the schema. Each key is checked and converted in
//  one pass: unknown and duplicate keys, a missing required one, the wrong shape and a failed
//  check are errors naming where (file and path to the key). Values convert by the member's type:
//    std::string               a scalar
//    bool, integers, floats    a scalar: true / false; range checked (floats: also .inf, .nan)
//    enums                     a scalar: a name in dao::names<E>
//    std::vector<T>            a sequence of T; for strings a scalar is its lines too
//    std::optional<T>          T when given
//    a DAO                     a map, read the same way
//    dao::entries<T>           a map of any keys to T, in order (a key check sees each)
//    std::variant<Ts...>       the first alternative the node's shape fits
//    dao::text<T>              a scalar kept as written, parsed now unless it uses ${...}
//    YAML::Node                anything, as written
//    dao::OneOf<Mode, Ds...>   a map: "mode", a name of Mode, and that mode's D's fields beside it
//  A field whose need is a dao::when is read only while its enum (a field before it) has its
//  value; given otherwise it is an error naming the enum and that value.
//  A DAO with `static void check(D const&, std::string const& where)` is checked after its fields.

#include "mkn/kul/dao.hpp"
#include "mkn/kul/dao/one_of.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/string.hpp"
#include "yaml-cpp/yaml.h"

#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <variant>
#include <vector>

namespace mkn::kul::dao {

// a map of any keys, in order
template <typename T>
using entries = std::vector<std::pair<std::string, T>>;

// D from node, where names it in errors (a file, then the path to each key)
template <Dao D>
D read(YAML::Node const& node, std::string const& where);
template <Dao D>
void read(YAML::Node const& node, D& dao, std::string const& where);
// any one value the readers take (a list, a variant, ...): a key's on its own
template <typename T>
  requires(not Dao<T>)
T read(YAML::Node const& node, std::string const& where);

}  // namespace mkn::kul::dao

namespace mkn::kul::dao::detail {

template <typename T>
inline constexpr bool is_optional = false;
template <typename T>
inline constexpr bool is_optional<std::optional<T>> = true;

template <Parsed T>
void from(YAML::Node const& n, T& t, std::string const& where);  // a scalar
template <Parsed T>
void from(YAML::Node const& n, text<T>& t, std::string const& where);
bool uses_properties(std::string const& s);  // an unescaped ${
template <typename T>
void from(YAML::Node const& n, std::vector<T>& v, std::string const& where);
void from(YAML::Node const& n, std::vector<std::string>& v, std::string const& where);
void from(YAML::Node const& n, std::vector<bool>& v, std::string const& where);
template <typename T>
void from(YAML::Node const& n, std::optional<T>& o, std::string const& where);
template <typename T>
void from(YAML::Node const& n, entries<T>& e, std::string const& where);
template <typename... Ts>
void from(YAML::Node const& n, std::variant<Ts...>& v, std::string const& where);
void from(YAML::Node const& n, YAML::Node& raw, std::string const& where);  // as written
template <Dao D>
void from(YAML::Node const& n, D& d, std::string const& where);
// a map: "mode", a name of Mode, and that mode's DAO's fields beside it
template <typename Mode, typename... Daos>
void from(YAML::Node const& n, OneOf<Mode, Daos...>& o, std::string const& where);
// D's fields from the map node: also, a key read by the caller (a OneOf's mode)
template <Dao D>
void read_fields(YAML::Node const& node, D& dao, std::string const& where,
                 char const* also = nullptr);

// whether the node's shape is one T reads, for a variant's choice: as the readers above
template <typename T>
struct shape {
  static bool fits(YAML::Node const& n) { return n.IsScalar(); }
};
template <typename T>
struct shape<std::vector<T>> {  // a sequence of what T reads
  static bool fits(YAML::Node const& n) {
    if (!n.IsSequence()) return false;
    for (auto const& e : n)
      if (!shape<T>::fits(e)) return false;
    return true;
  }
};
template <>
struct shape<std::vector<std::string>> {  // a scalar's lines too
  static bool fits(YAML::Node const& n) {
    if (n.IsScalar()) return true;
    if (!n.IsSequence()) return false;
    for (auto const& e : n)
      if (!e.IsScalar()) return false;
    return true;
  }
};
template <>
struct shape<YAML::Node> {  // anything
  static bool fits(YAML::Node const&) { return true; }
};
template <typename T>
struct shape<entries<T>> {
  static bool fits(YAML::Node const& n) { return n.IsMap(); }
};
template <typename T>
struct shape<std::optional<T>> : shape<T> {};
template <typename... Ts>
struct shape<std::variant<Ts...>> {
  static bool fits(YAML::Node const& n) { return (shape<Ts>::fits(n) or ...); }
};
template <typename T>
  requires Dao<T>
struct shape<T> {
  static bool fits(YAML::Node const& n) { return n.IsMap(); }
};
template <typename Mode, typename... Daos>
struct shape<OneOf<Mode, Daos...>> {
  static bool fits(YAML::Node const& n) { return n.IsMap(); }
};

std::string scalar(YAML::Node const& n, std::string const& where);
template <typename T, typename Check, typename N>
void check(kv<T, Check, N> const& field, std::string const& where);
template <typename T, typename N>
void check(kv<T, NoCheck, N> const& field, std::string const& where);
template <typename T, typename Check, typename N>
void check(kv<std::optional<T>, Check, N> const& field, std::string const& where);
template <typename T, typename N>
void check(kv<std::optional<T>, NoCheck, N> const& field, std::string const& where);
template <Dao D>
void check(D const& dao, std::string const& where);  // no D::check
template <Dao D>
  requires requires(D const& d, std::string const& w) { D::check(d, w); }
void check(D const& dao, std::string const& where);

}  // namespace mkn::kul::dao::detail

template <mkn::kul::dao::Dao D>
auto mkn::kul::dao::read(YAML::Node const& node, std::string const& where) -> D {
  D dao{};
  read(node, dao, where);
  return dao;
}

template <mkn::kul::dao::Dao D>
void mkn::kul::dao::read(YAML::Node const& node, D& dao, std::string const& where) {
  detail::read_fields(node, dao, where);
}

template <mkn::kul::dao::Dao D>
void mkn::kul::dao::detail::read_fields(YAML::Node const& node, D& dao, std::string const& where,
                                        char const* const also) {
  if (!node.IsMap()) KEXCEPT(Exception, where + ": a map expected");
  auto fields = D::fields(dao);
  std::unordered_set<std::string> seen;
  for (auto const& kv : node) {
    auto const key = kv.first.Scalar();
    if (!seen.insert(key).second) KEXCEPT(Exception, where + ": duplicate key " + key);
    bool known = also and key == also;
    std::apply([&](auto&... f) { ((known = known or key == f.name), ...); }, fields);
    if (!known) KEXCEPT(Exception, where + ": unexpected key " + key);
  }
  std::apply(
      [&](auto&... f) {
        (
            [&](auto& field) {
              auto const at = where + "." + field.name;
              if (also and std::string_view{field.name} == also)
                KEXCEPT(Exception, at + ": the name of its OneOf's mode key");
              if constexpr (requires { field.need.on; }) {  // a when: after its enum
                auto const [on, index] = detail::field_of(fields, &field.need.on);
                if (index >= detail::field_of(fields, &field.value).second)
                  KEXCEPT(Exception, at + ": its when's enum is not a field before it");
                if (!detail::active(field.need)) {
                  if (node[field.name])
                    KEXCEPT(Exception,
                            at + ": only with " + on + ": " + detail::value_name(field.need.is));
                  return;
                }
              }
              if (!node[field.name]) {
                if (detail::need_of(field.need) == Need::required)
                  KEXCEPT(Exception, at + ": required");
                return;
              }
              detail::from(node[field.name], field.value, at);
              detail::check(field, at);
            }(f),
            ...);
      },
      fields);
  detail::check(dao, where);
}

template <typename T>
  requires(not mkn::kul::dao::Dao<T>)
auto mkn::kul::dao::read(YAML::Node const& node, std::string const& where) -> T {
  T t{};
  detail::from(node, t, where);
  return t;
}

inline std::string mkn::kul::dao::detail::scalar(YAML::Node const& n, std::string const& where) {
  if (!n.IsScalar()) KEXCEPT(Exception, where + ": a value expected");
  return n.Scalar();
}

template <mkn::kul::dao::Parsed T>
void mkn::kul::dao::detail::from(YAML::Node const& n, T& t, std::string const& where) {
  parse(scalar(n, where), t, where);
}

template <mkn::kul::dao::Parsed T>
void mkn::kul::dao::detail::from(YAML::Node const& n, text<T>& t, std::string const& where) {
  t = {scalar(n, where), where};
  if (!uses_properties(t.raw)) parse(t.raw, t.value.emplace(), where);
}

inline bool mkn::kul::dao::detail::uses_properties(std::string const& s) {
  for (auto at = s.find("${"); at != std::string::npos; at = s.find("${", at + 1))
    if (at == 0 or s[at - 1] != '\\') return true;
  return false;
}

template <typename T>
void mkn::kul::dao::detail::from(YAML::Node const& n, std::vector<T>& v, std::string const& where) {
  if (!n.IsSequence()) KEXCEPT(Exception, where + ": a list expected");
  v.clear();
  for (std::size_t i = 0; i < n.size(); ++i)
    from(n[i], v.emplace_back(), where + "[" + std::to_string(i) + "]");
}

inline void mkn::kul::dao::detail::from(YAML::Node const& n, std::vector<std::string>& v,
                                        std::string const& where) {
  v.clear();
  if (n.IsScalar()) {  // a string is a list of one: a scalar is its lines
    for (auto const& l : mkn::kul::String::LINES(n.Scalar())) v.push_back(l);
    return;
  }
  if (!n.IsSequence()) KEXCEPT(Exception, where + ": a value or a list expected");
  for (std::size_t i = 0; i < n.size(); ++i)
    from(n[i], v.emplace_back(), where + "[" + std::to_string(i) + "]");
}

inline void mkn::kul::dao::detail::from(YAML::Node const& n, std::vector<bool>& v,
                                        std::string const& where) {
  if (!n.IsSequence()) KEXCEPT(Exception, where + ": a list expected");
  v.clear();
  for (std::size_t i = 0; i < n.size(); ++i) {
    bool b = false;  // emplace_back gives a proxy, not a bool&
    from(n[i], b, where + "[" + std::to_string(i) + "]");
    v.push_back(b);
  }
}

template <typename T>
void mkn::kul::dao::detail::from(YAML::Node const& n, std::optional<T>& o,
                                 std::string const& where) {
  if (!is_one_of<T> or !o) o.emplace();  // a OneOf held already: its values the defaults
  from(n, *o, where);
}

template <typename T>
void mkn::kul::dao::detail::from(YAML::Node const& n, entries<T>& e, std::string const& where) {
  if (!n.IsMap()) KEXCEPT(Exception, where + ": a map expected");
  e.clear();
  for (auto const& kv : n) {
    if (!kv.first.IsScalar() && !kv.first.IsNull())
      KEXCEPT(Exception, where + ": a key must be a value, not a list or a map");
    auto const key = kv.first.Scalar();
    for (auto const& had : e)
      if (had.first == key) KEXCEPT(Exception, where + ": duplicate key " + key);
    from(kv.second, e.emplace_back(key, T{}).second, where + "." + key);
  }
}

template <typename... Ts>
void mkn::kul::dao::detail::from(YAML::Node const& n, std::variant<Ts...>& v,
                                 std::string const& where) {
  bool done = false;
  (
      [&] {
        if (done or !shape<Ts>::fits(n)) return;
        // a OneOf held already: its values the defaults
        if (!is_one_of<Ts> or !std::holds_alternative<Ts>(v)) v.template emplace<Ts>();
        from(n, std::get<Ts>(v), where);
        done = true;
      }(),
      ...);
  if (!done) KEXCEPT(Exception, where + ": no accepted shape");
}

inline void mkn::kul::dao::detail::from(YAML::Node const& n, YAML::Node& raw, std::string const&) {
  raw.reset(n);  // rebinds raw, never assigns: a Node's operator= writes into the node it refers to
}

template <mkn::kul::dao::Dao D>
void mkn::kul::dao::detail::from(YAML::Node const& n, D& d, std::string const& where) {
  read(n, d, where);
}

template <typename T, typename Check, typename N>
void mkn::kul::dao::detail::check(kv<T, Check, N> const& field, std::string const& where) {
  field.check(field.value, where);
}

template <typename T, typename N>
void mkn::kul::dao::detail::check(kv<T, NoCheck, N> const&, std::string const&) {}

template <typename T, typename Check, typename N>
void mkn::kul::dao::detail::check(kv<std::optional<T>, Check, N> const& field,
                                  std::string const& where) {
  if (field.value) field.check(*field.value, where);
}

template <typename T, typename N>
void mkn::kul::dao::detail::check(kv<std::optional<T>, NoCheck, N> const&, std::string const&) {}

template <mkn::kul::dao::Dao D>
void mkn::kul::dao::detail::check(D const&, std::string const&) {}

template <mkn::kul::dao::Dao D>
  requires requires(D const& d, std::string const& w) { D::check(d, w); }
void mkn::kul::dao::detail::check(D const& dao, std::string const& where) {
  D::check(dao, where);
}

template <typename Mode, typename... Daos>
void mkn::kul::dao::detail::from(YAML::Node const& n, OneOf<Mode, Daos...>& o,
                                 std::string const& where) {
  if (!n.IsMap()) KEXCEPT(Exception, where + ": a map expected");
  if (!n["mode"]) KEXCEPT(Exception, where + ".mode: required");
  Mode m{};
  parse(scalar(n["mode"], where + ".mode"), m, where + ".mode");
  auto const read_mode = [&]<std::size_t I>() {
    auto constexpr mode = static_cast<Mode>(I);
    // a DAO the C++ held already, read in place: its values the defaults
    if (o.template holds<mode>())
      o.mode = mode;  // another may be active
    else
      o.template set<mode>({});
    read_fields(n, o.template get<mode>(), where, "mode");
  };
  [&]<std::size_t... I>(std::index_sequence<I...>) {
    ((static_cast<std::size_t>(m) == I ? (read_mode.template operator()<I>(), 0) : 0), ...);
  }(std::make_index_sequence<sizeof...(Daos)>{});
}

#endif  // MKN_KUL_DAO_YAML_HPP_
