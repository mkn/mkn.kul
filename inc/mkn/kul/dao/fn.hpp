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
#ifndef MKN_KUL_DAO_FN_HPP_
#define MKN_KUL_DAO_FN_HPP_

// MKN_KUL_DAO_FN alone: a function taking a parameter set also callable with its members, the set
//  made on the fly; without the rest of dao.hpp (strings, variants, text conversion)

// what the macro expands to uses, there: exported to where it is used
#include "mkn/kul/lang/cpp/compiler/def/warning.hpp"  // IWYU pragma: export
#include <type_traits>                                // IWYU pragma: export
#include <utility>                                    // IWYU pragma: export

// a DAO of DAOs filled from its leaves, flat (brace elision): -Wmissing-braces flags it (clang's
//  -Wall, gcc's when asked for; MSVC has no such warning). Around code filling one so
//  (MKN_KUL_DAO_FN's overload, a forwarding constructor)
#if defined(_MSC_VER) && !defined(__clang__)
#define MKN_KUL_DAO_ELISION_BEGIN
#define MKN_KUL_DAO_ELISION_END
#else
// clang-format off
#define MKN_KUL_DAO_ELISION_BEGIN MKN_KUL_DISABLE_WARNING(missing-braces, missing-braces, 0)
#define MKN_KUL_DAO_ELISION_END MKN_KUL_ENABLE_WARNING(missing-braces, missing-braces, 0)
// clang-format on
#endif

// fn(Dao const&) also callable as fn(args...), for templates where `{args...}` can't be deduced:
//  Dao is a template name deduced from the braces, it cannot be parenthesised. ret: the return
//  type with any attributes and specifiers ([[nodiscard]] int, constexpr void; decltype(auto)
//  returns what fn returns, a reference as one). A nested DAO takes its leaves flat
// NOLINTBEGIN(bugprone-macro-parentheses)
#define MKN_KUL_DAO_FN(ret, fn, Dao)                                                             \
  MKN_KUL_DAO_ELISION_BEGIN                                                                      \
  ret fn(auto&& first, auto&&... args)                                                           \
    requires(not std::is_same_v<std::decay_t<decltype(first)>,                                   \
                                decltype(Dao{std::forward<decltype(first)>(first),               \
                                             std::forward<decltype(args)>(args)...})>)           \
  {                                                                                              \
    return fn(Dao{std::forward<decltype(first)>(first), std::forward<decltype(args)>(args)...}); \
  }                                                                                              \
  MKN_KUL_DAO_ELISION_END
// NOLINTEND(bugprone-macro-parentheses)

#endif  // MKN_KUL_DAO_FN_HPP_
