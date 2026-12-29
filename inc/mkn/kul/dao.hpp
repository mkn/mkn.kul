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
#ifndef MKN_KUL_DAO_HPP_
#define MKN_KUL_DAO_HPP_

// DAOs: plain parameter sets, one definition per DAO in every storage mode: val owns its data
//  (stored, queued, sent), ref / crt are views of one for a call (a parameter only, never kept).
//  Members of 8 bytes or less that are trivially copyable are values in those modes. col / ccol:
//  a row of columns (dao/columns.hpp), every member a reference into its columns

#include "mkn/kul/except.hpp"
#include "mkn/kul/dao/fn.hpp"  // IWYU pragma: export

#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace mkn::kul::dao {

enum class Mode : std::uint8_t { val, ref, crt, col, ccol };
// written: values as written, a typed one kept as text<T> until resolved (properties); resolved:
//  the values themselves, what is encoded (bon, CBOR) and used
enum class Stage : std::uint8_t { resolved, written };

struct Spec {
  Mode mode = Mode::val;
  Stage stage = Stage::resolved;
};

inline constexpr Spec val{}, ref{.mode = Mode::ref}, crt{.mode = Mode::crt}, col{.mode = Mode::col},
    ccol{.mode = Mode::ccol}, written{.stage = Stage::written};

template <typename T>
concept Small = std::is_trivially_copyable_v<T> and sizeof(T) <= 8;

// how a member of type T lies in columns, and its reference at a row: defined in dao/columns.hpp
//  for trivially copyable scalars and std::arrays of them, specialised for others
template <typename T>
struct column;  // IWYU pragma: keep (specialised by users)

namespace detail {
template <Spec S, typename T>
struct of {
  using type = std::conditional_t<S.mode == Mode::val or Small<T>, T,
                                  std::conditional_t<S.mode == Mode::ref, T&, T const&>>;
};
template <Spec S, typename T>
  requires(S.mode == Mode::col)
struct of<S, T> {
  using type = typename column<T>::reference;
};
template <Spec S, typename T>
  requires(S.mode == Mode::ccol)
struct of<S, T> {
  using type = typename column<T const>::reference;
};
}  // namespace detail

// T, T& or T const& for S; a column reference in col / ccol
template <Spec S, typename T>
using of = typename detail::of<S, T>::type;

// a string is a list of chars, a special case: std::string
template <Spec S, typename T>
using list = of<S, std::conditional_t<std::is_same_v<T, char>, std::string, std::vector<T>>>;

template <Spec S>
using string = list<S, char>;

class Exception : public mkn::kul::Exception {
 public:
  Exception(char const* f, std::uint16_t const& l, std::string const& s)
      : mkn::kul::Exception(f, l, s) {}
};

// enum <-> name, specialised per enum: `static constexpr std::string_view of[]`, index = value
template <typename E>
struct names;  // IWYU pragma: keep (specialised by users)

// t from s, the text of a value: YAML's scalars, bon's values, a resolved property
void parse(std::string const& s, std::string& t, std::string const& where);
void parse(std::string const& s, bool& t, std::string const& where);
template <typename T>
  requires(std::is_integral_v<T> and not std::is_same_v<T, bool>)
void parse(std::string const& s, T& t, std::string const& where);
template <std::floating_point T>
void parse(std::string const& s, T& t, std::string const& where);
template <typename E>
  requires std::is_enum_v<E>
void parse(std::string const& s, E& t, std::string const& where);

template <typename T>
concept Parsed = requires(std::string const& s, T& t) { parse(s, t, s); };

// a value as written and the type it is: parsed where it is read, so errors come then, unless
//  it uses ${...}: then the caller resolves it first (get), the error still naming where
template <Parsed T>
struct text {
  std::string raw{}, where{};
  std::optional<T> value{};  // parsed at read: raw has no ${

  T get(auto const& resolve) const;  // value, else raw resolved by resolve(raw) and parsed
};

// T for S: text<T> as written, else of<S, T>
template <Spec S, typename T>
using typed = std::conditional_t<S.stage == Stage::written, text<T>, of<S, T>>;

// a typed member's default in either stage: `dao::typed<S, double> atol = dao::initial<S>(1e-13);`
// (the constraints spelled as at their definitions: MSVC matches them by their tokens)
template <Spec S, typename T>
  requires(S.stage == mkn::kul::dao::Stage::written)
constexpr auto initial(T const value) -> typed<S, T>;
template <Spec S, typename T>
  requires(S.stage == mkn::kul::dao::Stage::resolved and
           not std::is_reference_v<mkn::kul::dao::typed<S, T>>)
constexpr auto initial(T const value) -> typed<S, T>;  // a view refers to its value's: none

// whether a member's key may be missing where a DAO is read
enum class Need : std::uint8_t { optional, required };
inline constexpr Need optional = Need::optional, required = Need::required;

struct NoCheck {};

// a member read only while a member read before it, an enum, has one value: given otherwise it
//  is an error naming that value; need applies while it is read
//    dao::kv{"tagging", self.tagging, dao::when{self.refinement, Refinement::tagging}}
template <typename E>
struct when {
  E const& on;
  E is;
  Need need = Need::optional;
};
template <typename E>
when(E const&, E) -> when<E>;
template <typename E>
when(E const&, E, Need) -> when<E>;

// a member's name, a reference to it, whether it must be given (a Need, or a when) and a check
//  of its value where it is read (check(value, where) throws)
template <typename T, typename Check = NoCheck, typename N = Need>
struct kv {
  char const* name;
  T& value;
  N need = N{};
  Check check{};
};

// a DAO: `static auto fields(auto& self)` returns its members as kv in order (its one member
//  list). Members need not follow the mode: a fixed type (std::string, std::string const&) is
//  that type in every mode
template <typename T>
concept Dao = requires(T& t) { T::fields(t); };

// a DAO in modes: `template <Spec O> using with` names it in another mode
template <typename T>
concept Moded = Dao<T> and requires { typename T::template with<val>; };

// dao in mode O: val copies, ref / crt refer to dao's members (a const dao gives no ref)
template <Spec O>
auto as(Moded auto& dao);

// a written dao resolved: each text<T> by get(resolve), nested DAOs, lists, optionals, variants
//  and entries in turn, the rest copied
template <Spec O = val>
auto resolve(Moded auto const& dao, auto const& resolve);

}  // namespace mkn::kul::dao

namespace mkn::kul::dao::detail {

// a field's need: whether it is read (a when's enum at its value), and what it needs then
constexpr bool active(Need) { return true; }
template <typename E>
bool active(when<E> const& w) {
  return w.on == w.is;
}
constexpr Need need_of(Need const n) { return n; }
template <typename E>
Need need_of(when<E> const& w) {
  return w.need;
}
// the value a when is read at: its name in dao::names<E>, else its number
template <typename E>
std::string value_name(E const e) {
  if constexpr (requires { names<E>::of; })
    return std::string{names<E>::of[static_cast<std::size_t>(e)]};
  else
    return std::to_string(static_cast<long long>(e));
}
// the field of fields (a tuple of kv) holding member, a T: its name and index (what a when names
//  in errors, and whether it comes before), the first that does; by type and address, as a
//  field's first member shares its address
template <typename T>
std::pair<char const*, std::size_t> field_of(auto const& fields, T const* const member) {
  auto constexpr size = std::tuple_size_v<std::decay_t<decltype(fields)>>;
  std::pair<char const*, std::size_t> out{"?", size};
  std::size_t i = 0;
  std::apply(
      [&](auto const&... f) {
        (
            [&](auto const& field) {
              if constexpr (std::is_same_v<std::decay_t<decltype(field.value)>, T>)
                if (out.second == size and &field.value == member) out = {field.name, i};
              ++i;
            }(f),
            ...);
      },
      fields);
  return out;
}

// where from_chars starts: after one leading '+' (it takes none), never before a second sign
char const* number_begin(std::string const& s);

// walked by settle, not copied: what may hold a text<T> somewhere inside
template <typename T>
inline constexpr bool composite = Dao<T>;
template <typename T>
inline constexpr bool composite<text<T>> = true;
template <typename T>
inline constexpr bool composite<std::optional<T>> = true;
template <typename T>
inline constexpr bool composite<std::vector<T>> = true;
template <typename T>
inline constexpr bool composite<std::pair<std::string, T>> = true;
template <typename... Ts>
inline constexpr bool composite<std::variant<Ts...>> = true;

template <typename T>
  requires(not mkn::kul::dao::detail::composite<T>)      // spelled as at its definition (MSVC)
void settle(T const& from, T& to, auto const& resolve);  // copied
template <typename T>
void settle(text<T> const& from, T& to, auto const& resolve);
// a member written in every mode (a fixed type): resolved too, its value set, raw kept
template <typename T>
void settle(text<T> const& from, text<T>& to, auto const& resolve);
template <typename A, typename B>
void settle(std::optional<A> const& from, std::optional<B>& to, auto const& resolve);
template <typename A, typename B>
void settle(std::vector<A> const& from, std::vector<B>& to, auto const& resolve);
// a list or variant of plain values, the same type each side: copied (vector<bool>'s elements are
//  proxies, an alternative need not be default constructible)
template <typename T>
  requires(not mkn::kul::dao::detail::composite<T>)
void settle(std::vector<T> const& from, std::vector<T>& to, auto const& resolve);
template <typename... Ts>
  requires((not mkn::kul::dao::detail::composite<Ts>) && ...)
void settle(std::variant<Ts...> const& from, std::variant<Ts...>& to, auto const& resolve);
template <typename A, typename B>
void settle(std::pair<std::string, A> const& from, std::pair<std::string, B>& to,
            auto const& resolve);
template <typename... As, typename... Bs>
void settle(std::variant<As...> const& from, std::variant<Bs...>& to, auto const& resolve);
template <Dao A, Dao B>
void settle(A const& from, B& to, auto const& resolve);  // field by field, the same type too

}  // namespace mkn::kul::dao::detail

template <mkn::kul::dao::Spec O>
auto mkn::kul::dao::as(Moded auto& dao) {
  using Dao_t = std::remove_cvref_t<decltype(dao)>;
  using With = typename Dao_t::template with<O>;
  if constexpr (O.mode == Mode::ref or O.mode == Mode::crt) {
    using From = decltype(Dao_t::fields(dao));
    using To = decltype(With::fields(std::declval<With&>()));
    // a reference member bound to the source's own value, not one converted (a column's array)
    static_assert(
        []<std::size_t... I>(std::index_sequence<I...>) {
          return ([]<typename F, typename T>(F*, T*) {
            return Small<std::remove_cv_t<T>> or
                   std::is_convertible_v<std::remove_cv_t<F>*, std::remove_cv_t<T>*>;
          }(static_cast<
                      std::remove_reference_t<decltype(std::get<I>(std::declval<From&>()).value)>*>(
                      nullptr),
                  static_cast<
                      std::remove_reference_t<decltype(std::get<I>(std::declval<To&>()).value)>*>(
                      nullptr)) &&
                  ...);
        }(std::make_index_sequence<std::tuple_size_v<std::remove_cvref_t<From>>>{}),
        "dao::as: a reference to a temporary (a column's array): as<val> copies");
  }
  return std::apply([](auto&&... f) { return With{f.value...}; },
                    std::remove_cvref_t<decltype(dao)>::fields(dao));
}

template <mkn::kul::dao::Spec O>
auto mkn::kul::dao::resolve(Moded auto const& dao, auto const& resolve) {
  typename std::remove_cvref_t<decltype(dao)>::template with<O> out{};
  detail::settle(dao, out, resolve);
  return out;
}

template <mkn::kul::dao::Spec S, typename T>
  requires(S.stage == mkn::kul::dao::Stage::written)
constexpr auto mkn::kul::dao::initial(T const value) -> typed<S, T> {
  return text<T>{.value = value};
}

template <mkn::kul::dao::Spec S, typename T>
  requires(S.stage == mkn::kul::dao::Stage::resolved and
           not std::is_reference_v<mkn::kul::dao::typed<S, T>>)
constexpr auto mkn::kul::dao::initial(T const value) -> typed<S, T> {
  return value;
}

inline void mkn::kul::dao::parse(std::string const& s, std::string& t, std::string const&) {
  t = s;
}

inline void mkn::kul::dao::parse(std::string const& s, bool& t, std::string const& where) {
  if (s != "true" and s != "false") KEXCEPT(Exception, where + ": true or false, not " + s);
  t = s == "true";
}

template <typename T>
  requires(std::is_integral_v<T> and not std::is_same_v<T, bool>)
void mkn::kul::dao::parse(std::string const& s, T& t, std::string const& where) {
  auto const [end, ec] = std::from_chars(detail::number_begin(s), s.data() + s.size(), t);
  if (ec != std::errc{} or end != s.data() + s.size() or s.empty())
    KEXCEPT(Exception, where + ": not a number in range: " + s);
}

template <std::floating_point T>
void mkn::kul::dao::parse(std::string const& s, T& t, std::string const& where) {
  // YAML 1.2's core schema spells infinity and NaN .inf, -.inf, .nan
  if (s == ".inf" or s == ".Inf" or s == ".INF" or s == "+.inf" or s == "+.Inf" or s == "+.INF")
    return void(t = std::numeric_limits<T>::infinity());
  if (s == "-.inf" or s == "-.Inf" or s == "-.INF")
    return void(t = -std::numeric_limits<T>::infinity());
  if (s == ".nan" or s == ".NaN" or s == ".NAN")
    return void(t = std::numeric_limits<T>::quiet_NaN());
  auto const [end, ec] = std::from_chars(detail::number_begin(s), s.data() + s.size(), t);
  if (ec != std::errc{} or end != s.data() + s.size() or s.empty())
    KEXCEPT(Exception, where + ": not a number in range: " + s);
}

template <typename E>
  requires std::is_enum_v<E>
void mkn::kul::dao::parse(std::string const& s, E& t, std::string const& where) {
  std::string valid;
  for (std::size_t i = 0; i < std::size(names<E>::of); ++i) {
    if (s == names<E>::of[i]) return void(t = static_cast<E>(i));
    valid += i ? ", " : "";
    valid += names<E>::of[i];
  }
  KEXCEPT(Exception, where + ": " + s + " is not one of " + valid);
}

template <mkn::kul::dao::Parsed T>
auto mkn::kul::dao::text<T>::get(auto const& resolve) const -> T {
  if (value) return *value;
  T t{};
  parse(resolve(raw), t, where);
  return t;
}

inline char const* mkn::kul::dao::detail::number_begin(std::string const& s) {
  bool const plus = s.starts_with('+') and not(s.size() > 1 and (s[1] == '+' or s[1] == '-'));
  return s.data() + (plus ? 1 : 0);
}

template <typename T>
  requires(not mkn::kul::dao::detail::composite<T>)
void mkn::kul::dao::detail::settle(T const& from, T& to, auto const&) {
  to = from;
}

template <typename T>
void mkn::kul::dao::detail::settle(text<T> const& from, T& to, auto const& resolve) {
  to = from.get(resolve);
}

template <typename T>
void mkn::kul::dao::detail::settle(text<T> const& from, text<T>& to, auto const& resolve) {
  to = from;
  if (!to.value) to.value = from.get(resolve);
}

template <typename A, typename B>
void mkn::kul::dao::detail::settle(std::optional<A> const& from, std::optional<B>& to,
                                   auto const& resolve) {
  if (from)
    settle(*from, to.emplace(), resolve);
  else
    to.reset();  // not the destination's default
}

template <typename A, typename B>
void mkn::kul::dao::detail::settle(std::vector<A> const& from, std::vector<B>& to,
                                   auto const& resolve) {
  to.clear();
  for (auto const& f : from) settle(f, to.emplace_back(), resolve);
}

template <typename A, typename B>
void mkn::kul::dao::detail::settle(std::pair<std::string, A> const& from,
                                   std::pair<std::string, B>& to, auto const& resolve) {
  to.first = from.first;
  settle(from.second, to.second, resolve);
}

template <typename... As, typename... Bs>
void mkn::kul::dao::detail::settle(std::variant<As...> const& from, std::variant<Bs...>& to,
                                   auto const& resolve) {
  // an alternative of the same plain type each side copied: it need not be default constructible
  auto const alt = [&]<std::size_t I>() {
    using A = std::variant_alternative_t<I, std::variant<As...>>;
    using B = std::variant_alternative_t<I, std::variant<Bs...>>;
    if constexpr (std::is_same_v<A, B> and not composite<A>)
      to.template emplace<I>(std::get<I>(from));
    else
      settle(std::get<I>(from), to.template emplace<I>(), resolve);
  };
  [&]<std::size_t... I>(std::index_sequence<I...>) {
    ((from.index() == I ? alt.template operator()<I>() : void()), ...);
  }(std::index_sequence_for<As...>{});
}

template <typename T>
  requires(not mkn::kul::dao::detail::composite<T>)
void mkn::kul::dao::detail::settle(std::vector<T> const& from, std::vector<T>& to, auto const&) {
  to = from;
}

template <typename... Ts>
  requires((not mkn::kul::dao::detail::composite<Ts>) && ...)
void mkn::kul::dao::detail::settle(std::variant<Ts...> const& from, std::variant<Ts...>& to,
                                   auto const&) {
  to = from;
}

template <mkn::kul::dao::Dao A, mkn::kul::dao::Dao B>
void mkn::kul::dao::detail::settle(A const& from, B& to, auto const& resolve) {
  auto const src = A::fields(from);
  auto dst = B::fields(to);
  [&]<std::size_t... I>(std::index_sequence<I...>) {
    (settle(std::get<I>(src).value, std::get<I>(dst).value, resolve), ...);
  }(std::make_index_sequence<std::tuple_size_v<decltype(src)>>{});
}

#endif  // MKN_KUL_DAO_HPP_
