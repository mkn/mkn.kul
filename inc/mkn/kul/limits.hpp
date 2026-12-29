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
#ifndef MKN_KUL_LIMITS_HPP_
#define MKN_KUL_LIMITS_HPP_

// min / max under any platform's macros: windows.h defines min(a, b) and max(a, b), glibc's and
//  BSD's sys/param.h MIN(a, b) and MAX(a, b). A function-like macro only expands before a "(", so
//  the limits are variable templates and the functions have names no header takes

#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <limits>
#include <type_traits>

namespace mkn::kul {

template <typename T>
inline constexpr T max_v = (std::numeric_limits<T>::max)();

// for floating point types the smallest positive normal value, as std::numeric_limits: lowest_v
//  is the most negative
template <typename T>
inline constexpr T min_v = (std::numeric_limits<T>::min)();

template <typename T>
inline constexpr T lowest_v = std::numeric_limits<T>::lowest();

// a type's limits as functions: max_of<T>(), or of a value's type, max_of(value)
template <typename T>
MKN_KUL_FN_SIG_ALL_RET constexpr T max_of() {
  return max_v<T>;
}
template <typename T>
MKN_KUL_FN_SIG_ALL_RET constexpr T max_of(T const& /*value*/) {
  return max_v<T>;
}
template <typename T>
MKN_KUL_FN_SIG_ALL_RET constexpr T min_of() {
  return min_v<T>;
}
template <typename T>
MKN_KUL_FN_SIG_ALL_RET constexpr T min_of(T const& /*value*/) {
  return min_v<T>;
}

// two or more values: as std::max / std::min, the first of equal values, every argument of one type
// (no silent
//  conversions), by value
template <typename T, typename... Ts>
  requires(std::is_same_v<T, Ts> && ...)
MKN_KUL_FN_SIG_ALL_RET constexpr T max_of(T const& a, T const& b, Ts const&... more) {
  T const m = a < b ? b : a;
  if constexpr (sizeof...(Ts) > 0)
    return max_of(m, more...);
  else
    return m;
}

template <typename T, typename... Ts>
  requires(std::is_same_v<T, Ts> && ...)
MKN_KUL_FN_SIG_ALL_RET constexpr T min_of(T const& a, T const& b, Ts const&... more) {
  T const m = b < a ? b : a;
  if constexpr (sizeof...(Ts) > 0)
    return min_of(m, more...);
  else
    return m;
}

}  // namespace mkn::kul

#endif /* MKN_KUL_LIMITS_HPP_ */
