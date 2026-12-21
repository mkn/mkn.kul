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
#ifndef MKN_KUL_PRECISION_HPP_
#define MKN_KUL_PRECISION_HPP_

// Reduced precision storage: values kept in fewer bytes, read as their real type (double or float)
//  and written from it, every operation in it. Encoding rounds to nearest, encode(decode(x)) == x
//  bitwise. Storage words are uint16_t for an even number of bytes (alignof 2), else uint8_t,
//  accessed element-wise: char typed stores (and memcpy) may alias anything, the reals around them
//  included, which makes the compiler reload them after every encode. constexpr, host + device,
//  trivially copyable: device buffers, messages and files take them as raw bytes

#include "mkn/kul/lang/cpp/compiler/def.hpp"
#include "mkn/kul/lang/cpp/compiler/def/half.hpp"  // IWYU pragma: export

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <ostream>
#include <type_traits>

namespace mkn::kul {

static_assert(std::endian::native == std::endian::little, "precision types assume little endian");

template <std::size_t Bytes>
using precision_word_t = std::conditional_t<Bytes % 2 == 0, std::uint16_t, std::uint8_t>;

template <std::size_t Bytes>
using precision_words_t =
    std::array<precision_word_t<Bytes>, Bytes / sizeof(precision_word_t<Bytes>)>;

// a real type's layout: its bits as an unsigned integer of its size, its mantissa digits (the
//  implicit bit included, as std::numeric_limits<Real>::digits). From std::numeric_limits for
//  IEEE-754 binary types (double, float, a half type specialising it: half_float::half, C++23's
//  std::float16_t), mkn::kul::float16 / bfloat16 where the compiler has them;
//  specialise it for another one (CUDA's __half)
template <typename Real>
struct RealBits {
  static_assert(std::numeric_limits<Real>::is_iec559, "IEEE-754 binary floating point only");
  static constexpr std::uint32_t digits = std::numeric_limits<Real>::digits;
};

// the compiler's half types (lang/cpp/compiler/def/half.hpp): no std::numeric_limits before C++23
#if MKN_KUL_HAVE_FLOAT16
template <>
struct RealBits<float16> {
  static constexpr std::uint32_t digits = __FLT16_MANT_DIG__;
};
#endif

#if MKN_KUL_HAVE_BFLOAT16
template <>
struct RealBits<bfloat16> {
  static constexpr std::uint32_t digits = 8;
};
#endif

namespace detail {

template <typename Word, std::size_t N>
MKN_KUL_FN_SIG_ALL_RET constexpr std::uint64_t load_words(std::array<Word, N> const& src) {
  static_assert(sizeof(Word) * N <= 8);
  std::uint64_t u = 0;
  for (std::size_t i = 0; i < N; ++i)
    u |= static_cast<std::uint64_t>(src[i]) << (8 * sizeof(Word) * i);
  return u;
}

template <typename Word, std::size_t N>
MKN_KUL_FN_SIG_ALL constexpr void store_words(std::array<Word, N>& dst, std::uint64_t const u) {
  static_assert(sizeof(Word) * N <= 8);
  for (std::size_t i = 0; i < N; ++i) dst[i] = static_cast<Word>(u >> (8 * sizeof(Word) * i));
}

template <typename Real>
struct RealLayout {
  using uint_type =
      std::conditional_t<sizeof(Real) == 2, std::uint16_t,
                         std::conditional_t<sizeof(Real) == 4, std::uint32_t, std::uint64_t>>;
  static_assert(sizeof(Real) == sizeof(uint_type), "a real of 2, 4 or 8 bytes");
  static constexpr std::uint32_t bits = 8 * sizeof(Real);
  static constexpr std::uint32_t digits = RealBits<Real>::digits;
  static constexpr std::uint32_t sign_and_exponent = bits - digits + 1;
};

// a real to a stream: halves as floats (no operator<< for _Float16 in every standard library)
template <typename Real>
std::ostream& print_real(std::ostream& out, Real const r) {
  if constexpr (sizeof(Real) < sizeof(float))
    return out << static_cast<float>(r);
  else
    return out << r;
}

// compound assignment through the real type
template <typename Derived, typename Real>
struct PrecisionOps {
  using real_type = Real;

  MKN_KUL_FN_SIG_ALL constexpr Derived& operator+=(Real const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<Real>(self) + v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator-=(Real const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<Real>(self) - v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator*=(Real const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<Real>(self) * v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator/=(Real const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<Real>(self) / v;
  }

  friend std::ostream& operator<<(std::ostream& out, Derived const& d) {
    return print_real(out, static_cast<Real>(d));
  }
};

// a real as == compares it: a half (float16, bfloat16) widened to float, which holds both, so
//  mixed halves never round into each other; wider ones as they are. gcc (14) folds == of a
//  float16 and a bfloat16 both widened into a float16 ==, rounding the bfloat16 (2^-30 == 0):
//  an empty asm keeps it a float at run time
template <typename R>
MKN_KUL_FN_SIG_ALL_RET constexpr auto compared(R const r) {
  if constexpr (sizeof(R) < sizeof(float)) {
    float f = static_cast<float>(r);
#if defined(__GNUC__) && !defined(__clang__)
    if (!std::is_constant_evaluated()) __asm__("" : "+g"(f));
#endif
    return f;
  } else {
    return r;
  }
}

}  // namespace detail

// a Real's Bytes most significant bytes: sign, the whole exponent and the leading mantissa bits
//  (double: 8 * Bytes - 12, float: 8 * Bytes - 9, half: 8 * Bytes - 6), the dropped ones rounded to
//  nearest, ties to even. The exponent is whole, so the range is Real's, infinities included; a NaN
//  stays a NaN, quiet. sizeof(Real) bytes: Real, exactly; TruncatedFloat<2> is bfloat16, a half's 1
//  byte FP8 E5M2
template <typename Real, std::size_t Bytes>
struct Truncated : detail::PrecisionOps<Truncated<Real, Bytes>, Real> {
  using real_bits = detail::RealLayout<Real>;
  using uint_type = typename real_bits::uint_type;
  static_assert(8 * Bytes >= real_bits::sign_and_exponent + 1 and Bytes <= sizeof(Real),
                "the sign, the exponent and a mantissa bit at least, within Real");
  static constexpr std::size_t bytes = Bytes;
  static constexpr std::uint32_t dropped_bits = real_bits::bits - 8 * Bytes;

  constexpr Truncated() = default;
  MKN_KUL_FN_SIG_ALL constexpr Truncated(Real const v) { *this = v; }

  MKN_KUL_FN_SIG_ALL constexpr Truncated& operator=(Real const v) {
    // in 64 bits: no promotions of a half's 16 bit integer to int
    std::uint64_t u = std::bit_cast<uint_type>(v);
    if constexpr (dropped_bits > 0) {
      if (!(v == v)) {  // NaN: its top bits, quiet (rounding could carry past them, to 0)
        u = (u >> dropped_bits) | std::uint64_t{1} << (real_bits::digits - 2 - dropped_bits);
        detail::store_words(words, u);
        return *this;
      }
      std::uint64_t const lsb = (u >> dropped_bits) & 1;
      // a carry out of the mantissa increments the exponent: the right rounding
      u += (std::uint64_t{1} << (dropped_bits - 1)) - 1 + lsb;
      u >>= dropped_bits;
    }
    detail::store_words(words, u);
    return *this;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr operator Real() const {
    return std::bit_cast<Real>(static_cast<uint_type>(detail::load_words(words) << dropped_bits));
  }

  precision_words_t<Bytes> words{};
};

template <std::size_t Bytes>
using TruncatedDouble = Truncated<double, Bytes>;  // 2 to 8 bytes

template <std::size_t Bytes>
using TruncatedFloat = Truncated<float, Bytes>;  // 2 to 4 bytes

// an unsigned fixed point in [0, 1), steps of 2^-(8 * Bytes), decoded to Real, rounded to nearest
//  (ties to even) and clamped to [0, 1 - 2^-(8 * Bytes)]: a value rounding up to 1 never wraps
//  to 0 (its cell would not have moved), negatives and NaN are 0. At most Real's mantissa digits
//  (double: 6 bytes, float: 3, half: 1): every step exact in Real
template <std::size_t Bytes, typename Real = double>
struct FixedPoint : detail::PrecisionOps<FixedPoint<Bytes, Real>, Real> {
  using real_bits = detail::RealLayout<Real>;
  static_assert(Bytes >= 1 and 8 * Bytes <= real_bits::digits, "Real holds the fraction's bits");
  static constexpr std::size_t bytes = Bytes;
  static constexpr std::uint32_t bits = 8 * Bytes;
  static constexpr std::uint64_t max = (std::uint64_t{1} << bits) - 1;

  // a function, not a constant: class type reals (half_float::half) construct at run time only
  MKN_KUL_FN_SIG_ALL_RET static constexpr Real scale() {
    return static_cast<Real>(std::uint64_t{1} << bits);
  }

  constexpr FixedPoint() = default;
  MKN_KUL_FN_SIG_ALL constexpr FixedPoint(Real const v) { *this = v; }

  MKN_KUL_FN_SIG_ALL constexpr FixedPoint& operator=(Real const v) {
    // every operation exact (a power of two scale, a truncation, a fraction below 1), the
    //  rounding by hand: whatever the floating point rounding mode (fesetround), not std::nearbyint
    //  (a libm call without SSE4.1, not constexpr)
    Real const s = v * scale();
    std::uint64_t u = 0;  // negatives, NaN
    if (s >= static_cast<Real>(max))
      u = max;
    else if (s > static_cast<Real>(0.f)) {
      u = static_cast<std::uint64_t>(s);
      Real const fraction = s - static_cast<Real>(u);
      Real const half = static_cast<Real>(.5f);
      if (fraction > half or (fraction == half and (u & 1))) ++u;  // at most max: s < max
    }
    detail::store_words(words, u);
    return *this;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr operator Real() const {
    return static_cast<Real>(detail::load_words(words)) / scale();
  }

  precision_words_t<Bytes> words{};
};

// T::real_type for the types above, else T
template <typename T>
struct real_type_of {
  using type = T;
};
template <typename T>
  requires requires { typename T::real_type; }
struct real_type_of<T> {
  using type = typename T::real_type;
};
template <typename T>
using real_type_t = typename real_type_of<T>::type;

// N values stored as T (a plain type or one of the above), read and written as its real type:
//  elements are their own write proxies. The layout of std::array<T, N>; converts from and to
//  any other precision through the real type. == compares values exactly (identity after round
//  trips through copies, packing, messages; not closeness), mixed precisions only equal where
//  both represent the value: +0 == -0, NaN != NaN
template <typename T, std::size_t N>
struct PrecisionArray {
  using value_type = T;
  using real_type = real_type_t<T>;
  static_assert(!std::is_integral_v<real_type>, "reals: == compares through the real types");

  constexpr PrecisionArray() = default;

  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray(std::array<real_type, N> const& from) {
    *this = from;
  }

  // each element decoded to its own real type first: one user conversion at a time
  template <typename U>
  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray(PrecisionArray<U, N> const& that) {
    *this = that;
  }

  template <typename U>
  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray& operator=(PrecisionArray<U, N> const& that) {
    for (std::size_t i = 0; i < N; ++i)
      data[i] = static_cast<real_type>(static_cast<real_type_t<U>>(that[i]));
    return *this;
  }

  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray& operator=(std::array<real_type, N> const& from) {
    for (std::size_t i = 0; i < N; ++i) data[i] = from[i];
    return *this;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr operator std::array<real_type, N>() const {
    std::array<real_type, N> to{};
    for (std::size_t i = 0; i < N; ++i) to[i] = data[i];
    return to;
  }

  template <typename U>
  MKN_KUL_FN_SIG_ALL_RET constexpr bool operator==(PrecisionArray<U, N> const& that) const {
    for (std::size_t i = 0; i < N; ++i)
      if (!(detail::compared(static_cast<real_type>(data[i])) ==
            detail::compared(static_cast<real_type_t<U>>(that[i]))))
        return false;
    return true;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr auto& operator[](std::size_t const i) { return data[i]; }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto& operator[](std::size_t const i) const { return data[i]; }

  MKN_KUL_FN_SIG_ALL_RET constexpr auto begin() { return data.begin(); }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto begin() const { return data.begin(); }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto end() { return data.end(); }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto end() const { return data.end(); }

  MKN_KUL_FN_SIG_ALL_RET static constexpr std::size_t size() { return N; }

  friend std::ostream& operator<<(std::ostream& out, PrecisionArray const& arr) {
    out << "[";
    for (std::size_t i = 0; i < N; ++i)
      detail::print_real(out << (i ? ", " : ""), static_cast<real_type>(arr[i]));
    return out << "]";
  }

  std::array<T, N> data{};
};

}  // namespace mkn::kul

#endif /* MKN_KUL_PRECISION_HPP_ */
