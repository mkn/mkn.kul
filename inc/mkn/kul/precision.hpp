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

// Reduced precision storage: values kept in fewer bytes, read as double and written from double,
//  every operation in double. Encoding rounds to nearest, encode(decode(x)) == x bitwise.
//  Storage words are uint16_t for an even number of bytes (alignof 2), else uint8_t, accessed
//  element-wise: char typed stores (and memcpy) may alias anything, the doubles around them
//  included, which makes the compiler reload them after every encode. constexpr, host + device,
//  trivially copyable: device buffers, messages and files take them as raw bytes

#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <type_traits>

namespace mkn::kul {

static_assert(std::endian::native == std::endian::little, "precision types assume little endian");

template <std::size_t Bytes>
using precision_word_t = std::conditional_t<Bytes % 2 == 0, std::uint16_t, std::uint8_t>;

template <std::size_t Bytes>
using precision_words_t =
    std::array<precision_word_t<Bytes>, Bytes / sizeof(precision_word_t<Bytes>)>;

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

// compound assignment through double
template <typename Derived>
struct PrecisionOps {
  using real_type = double;

  MKN_KUL_FN_SIG_ALL constexpr Derived& operator+=(double const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<double>(self) + v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator-=(double const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<double>(self) - v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator*=(double const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<double>(self) * v;
  }
  MKN_KUL_FN_SIG_ALL constexpr Derived& operator/=(double const v) {
    auto& self = static_cast<Derived&>(*this);
    return self = static_cast<double>(self) / v;
  }

  friend std::ostream& operator<<(std::ostream& out, Derived const& d) {
    return out << static_cast<double>(d);
  }
};

}  // namespace detail

// a double's Bytes most significant bytes: sign, the 11 exponent bits and 8 * Bytes - 12 mantissa
//  bits, the dropped ones rounded to nearest, ties to even. The exponent is whole, so the range
//  is a double's, infinities included, quiet NaNs stay NaN (a payload only in the dropped bits
//  may round to infinity). 8 bytes: a double, exactly
template <std::size_t Bytes>
struct TruncatedDouble : detail::PrecisionOps<TruncatedDouble<Bytes>> {
  static_assert(Bytes >= 2 and Bytes <= 8, "sign + exponent need 12 bits");
  static constexpr std::size_t bytes = Bytes;
  static constexpr std::uint32_t dropped_bits = 64 - 8 * Bytes;

  constexpr TruncatedDouble() = default;
  MKN_KUL_FN_SIG_ALL constexpr TruncatedDouble(double const v) { *this = v; }

  MKN_KUL_FN_SIG_ALL constexpr TruncatedDouble& operator=(double const v) {
    auto u = std::bit_cast<std::uint64_t>(v);
    if constexpr (dropped_bits > 0) {
      std::uint64_t const lsb = (u >> dropped_bits) & 1;
      // a carry out of the mantissa increments the exponent: the right rounding
      u += (std::uint64_t{1} << (dropped_bits - 1)) - 1 + lsb;
      u >>= dropped_bits;
    }
    detail::store_words(words, u);
    return *this;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr operator double() const {
    return std::bit_cast<double>(detail::load_words(words) << dropped_bits);
  }

  precision_words_t<Bytes> words{};
};

// an unsigned fixed point in [0, 1), steps of 2^-(8 * Bytes), rounded to nearest (ties to even)
//  and clamped to [0, 1 - 2^-(8 * Bytes)]: a value rounding up to 1 never wraps to 0 (its cell
//  would not have moved), negatives and NaN are 0. At most 6 bytes: 48 bits decode exactly into
//  a double's 53, more would not round trip
template <std::size_t Bytes>
struct FixedPoint : detail::PrecisionOps<FixedPoint<Bytes>> {
  static_assert(Bytes >= 1 and Bytes <= 6, "a double holds 6 bytes of fraction exactly");
  static constexpr std::size_t bytes = Bytes;
  static constexpr std::uint32_t bits = 8 * Bytes;
  static constexpr std::uint64_t max = (std::uint64_t{1} << bits) - 1;
  static constexpr double scale = static_cast<double>(std::uint64_t{1} << bits);

  constexpr FixedPoint() = default;
  MKN_KUL_FN_SIG_ALL constexpr FixedPoint(double const v) { *this = v; }

  MKN_KUL_FN_SIG_ALL constexpr FixedPoint& operator=(double const v) {
    // not std::nearbyint (a libm call without SSE4.1, not constexpr): for 0 <= s < 2^52,
    //  s + 2^52 has a unit ulp, the addition itself rounds to nearest even and the mantissa holds
    //  the rounded integer
    double constexpr magic = 4503599627370496.;  // 2^52
    std::uint64_t constexpr mantissa = (std::uint64_t{1} << 52) - 1;
    double const s = v * scale;
    std::uint64_t const u = !(s > 0) ? 0  // NaN too
                            : s >= static_cast<double>(max)
                                ? max
                                : std::bit_cast<std::uint64_t>(s + magic) & mantissa;
    detail::store_words(words, u);
    return *this;
  }

  MKN_KUL_FN_SIG_ALL_RET constexpr operator double() const {
    return static_cast<double>(detail::load_words(words)) / scale;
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

  constexpr PrecisionArray() = default;

  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray(std::array<real_type, N> const& from) {
    *this = from;
  }

  template <typename U>
  MKN_KUL_FN_SIG_ALL constexpr PrecisionArray(PrecisionArray<U, N> const& that) {
    for (std::size_t i = 0; i < N; ++i) data[i] = static_cast<real_type>(that[i]);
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
      if (!(static_cast<real_type>(data[i]) == static_cast<real_type_t<U>>(that[i]))) return false;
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
    for (std::size_t i = 0; i < N; ++i) out << (i ? ", " : "") << static_cast<real_type>(arr[i]);
    return out << "]";
  }

  std::array<T, N> data{};
};

}  // namespace mkn::kul

#endif /* MKN_KUL_PRECISION_HPP_ */
