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
//  Members of 8 bytes or less that are trivially copyable are values in every mode.

#include <cstddef>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace mkn::kul::dao {

enum class Mode { val, ref, crt };

struct Spec {
  Mode mode = Mode::val;
};

inline constexpr Spec val{}, ref{.mode = Mode::ref}, crt{.mode = Mode::crt};

template <typename T>
concept Small = std::is_trivially_copyable_v<T> and sizeof(T) <= 8;

// T, T& or T const& for S
template <Spec S, typename T>
using of = std::conditional_t<S.mode == Mode::val or Small<T>, T,
                              std::conditional_t<S.mode == Mode::ref, T&, T const&>>;

// a string is a list of chars, a special case: std::string
template <Spec S, typename T>
using list = of<S, std::conditional_t<std::is_same_v<T, char>, std::string, std::vector<T>>>;

template <Spec S>
using string = list<S, char>;

// a member's name and a reference to it
template <typename T>
struct kv {
  char const* name;
  T& value;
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

}  // namespace mkn::kul::dao

template <mkn::kul::dao::Spec O>
auto mkn::kul::dao::as(Moded auto& dao) {
  using With = typename std::remove_cvref_t<decltype(dao)>::template with<O>;
  return std::apply([](auto&&... f) { return With{f.value...}; },
                    std::remove_cvref_t<decltype(dao)>::fields(dao));
}

// fn(Dao const&) also callable as fn(args...), for templates where `{args...}` can't be deduced:
//  Dao is a template name deduced from the braces, it cannot be parenthesised
// NOLINTBEGIN(bugprone-macro-parentheses)
#define MKN_KUL_DAO_FN_IMPL_(attr, spec, fn, Dao, check)                                         \
  attr spec auto fn(auto&& first, auto&&... args)                                                \
    requires(not std::is_same_v<std::decay_t<decltype(first)>,                                   \
                                decltype(Dao{std::forward<decltype(first)>(first),               \
                                             std::forward<decltype(args)>(args)...})>)           \
  {                                                                                              \
    using Result_t [[maybe_unused]] = decltype(fn(                                               \
        Dao{std::forward<decltype(first)>(first), std::forward<decltype(args)>(args)...}));      \
    static_assert(check, #fn                                                                     \
                  ": MKN_KUL_DAO_RET_FN for a function returning void, use "                     \
                  "MKN_KUL_DAO_FN");                                                             \
    return fn(Dao{std::forward<decltype(first)>(first), std::forward<decltype(args)>(args)...}); \
  }
#define MKN_KUL_DAO_FN(spec, fn, Dao) MKN_KUL_DAO_FN_IMPL_(, spec, fn, Dao, true)
#define MKN_KUL_DAO_RET_FN(spec, fn, Dao) \
  MKN_KUL_DAO_FN_IMPL_([[nodiscard]], spec, fn, Dao, not std::is_void_v<Result_t>)
// NOLINTEND(bugprone-macro-parentheses)

#endif  // MKN_KUL_DAO_HPP_
