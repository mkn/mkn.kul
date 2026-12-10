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
#ifndef MKN_KUL_DAO_COLUMNS_HPP_
#define MKN_KUL_DAO_COLUMNS_HPP_

// A DAO laid out as columns (structure of arrays) and read as rows (an array of structures): its
//  fields() each in their own columns, a scalar one column, a std::array<T, N> N. Written once,
//  `template <dao::Spec S> struct P { dao::of<S, double> w; dao::of<S, std::array<double, 3>> v;
//  static auto fields(auto& self); };` is
//    P<val>   the row's values: the struct itself
//    P<col>   a row of columns: w a double&, v an array of references (p.v[1]); P<ccol> const
//  ColumnMapper<P> is a zip::Mapping: zip::Iterator<ColumnMapper<P>> runs over the rows, *it a
//  Row<P> (a P<col> that assigns, converts and swaps values), its value_type P<val>.
// P must be an aggregate whose fields() list its members in their declared order. column<T> is
//  defined for trivially copyable scalars and std::arrays of them; other member types need their
//  own specialisation (pointers, reference, at, first), not checked further.

#include "mkn/kul/dao.hpp"
#include "mkn/kul/for.hpp"
#include "mkn/kul/zip/iterator.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <tuple>
#include <cstddef>
#include <utility>
#include <type_traits>
#include <concepts>

namespace mkn::kul::dao {

template <typename T>
struct column;  // dao.hpp's, specialised below

// N references into N columns at one row: reads and writes values as a std::array<T, N> does
template <typename T, std::size_t N>
struct ColumnArray {
  using value_type = std::array<std::remove_const_t<T>, N>;
  static constexpr bool writable = !std::is_const_v<T>;

  std::array<T*, N> at;

  MKN_KUL_FN_SIG_ALL constexpr T& operator[](std::size_t const k) const { return *at[k]; }
  MKN_KUL_FN_SIG_ALL static constexpr std::size_t size() { return N; }

  MKN_KUL_FN_SIG_ALL constexpr operator value_type() const {
    value_type v;
    for (std::size_t k = 0; k < N; ++k) v[k] = *at[k];
    return v;
  }
  MKN_KUL_FN_SIG_ALL constexpr ColumnArray const& operator=(value_type const& v) const
    requires writable
  {
    for (std::size_t k = 0; k < N; ++k) *at[k] = v[k];
    return *this;
  }
  // values, not where they are
  MKN_KUL_FN_SIG_ALL constexpr ColumnArray const& operator=(ColumnArray const& that) const
    requires writable
  {
    return *this = static_cast<value_type>(that);
  }
  MKN_KUL_FN_SIG_ALL constexpr ColumnArray& operator=(ColumnArray const& that)
    requires writable
  {
    std::as_const(*this) = that;
    return *this;
  }
  ColumnArray(ColumnArray const&) = default;
  MKN_KUL_FN_SIG_ALL constexpr ColumnArray(std::array<T*, N> const& a) : at{a} {}

  MKN_KUL_FN_SIG_ALL friend constexpr void swap(
      ColumnArray const& a, ColumnArray const& b) noexcept(std::is_nothrow_swappable_v<T>)
    requires writable
  {
    for (std::size_t k = 0; k < N; ++k) std::ranges::swap(*a.at[k], *b.at[k]);
  }
};

template <typename T>
  requires(std::is_scalar_v<std::remove_const_t<T>> &&
           std::is_trivially_copyable_v<std::remove_const_t<T>>)
struct column<T> {
  using pointers = T*;
  using reference = T&;
  MKN_KUL_FN_SIG_ALL static constexpr reference at(pointers const p, std::ptrdiff_t const i) {
    return p[i];
  }
  MKN_KUL_FN_SIG_ALL static constexpr T* first(pointers const p) { return p; }
};

template <typename T, std::size_t N>
  requires(std::is_trivially_copyable_v<std::remove_const_t<T>>)
struct column<std::array<T, N>> {
  using pointers = std::array<T*, N>;
  using reference = ColumnArray<T, N>;
  MKN_KUL_FN_SIG_ALL static constexpr reference at(pointers const& p, std::ptrdiff_t const i) {
    return for_N_fold<N>([&](auto... ics) { return pointers{(p[ics] + i)...}; });
  }
  MKN_KUL_FN_SIG_ALL static constexpr T* first(pointers const& p) { return p[0]; }
};
template <typename T, std::size_t N>
  requires(std::is_trivially_copyable_v<T>)
struct column<std::array<T, N> const> {
  using pointers = std::array<T const*, N>;
  using reference = ColumnArray<T const, N>;
  MKN_KUL_FN_SIG_ALL static constexpr reference at(pointers const& p, std::ptrdiff_t const i) {
    return for_N_fold<N>([&](auto... ics) { return pointers{(p[ics] + i)...}; });
  }
  MKN_KUL_FN_SIG_ALL static constexpr T const* first(pointers const& p) { return p[0]; }
};

}  // namespace mkn::kul::dao

namespace mkn::kul::dao::detail {

template <typename>
struct kv_type;

template <typename T, typename Check>
struct kv_type<kv<T, Check>> {
  using type = T;
};

// D's member types, as fields() lists them
template <template <Spec> class D>
using fields_t = decltype(D<val>::fields(std::declval<D<val>&>()));
template <template <Spec> class D, std::size_t k>
using field_t = typename kv_type<std::tuple_element_t<k, fields_t<D>>>::type;

template <template <Spec> class D, Spec S, std::size_t k>
using column_t =
    column<std::conditional_t<S.mode == Mode::ccol, field_t<D, k> const, field_t<D, k>>>;

template <template <Spec> class D, Spec S, typename Seq>
struct columns_tuple;

template <template <Spec> class D, Spec S, std::size_t... ks>
struct columns_tuple<D, S, std::index_sequence<ks...>> {
  using type = std::tuple<typename column_t<D, S, ks>::pointers...>;
};

// each field of to assigned from from's (values, by fields() order)
MKN_KUL_FN_SIG_ALL constexpr void assign_fields(auto&& to, auto&& from) {
  auto const t = std::remove_cvref_t<decltype(to)>::fields(to);
  auto const f = std::remove_cvref_t<decltype(from)>::fields(from);
  for_N_fold<std::tuple_size_v<std::remove_const_t<decltype(t)>>>([&](auto... ics) {
    ((std::get<decltype(ics)::value>(t).value = std::get<decltype(ics)::value>(f).value), ...);
  });
}

}  // namespace mkn::kul::dao::detail

namespace mkn::kul::dao {

// a row of D's columns: D<col> (D<ccol>), assigned, converted and swapped as values
template <template <Spec> class D, Spec S = col>
struct Row : D<S> {
  using value_type = D<val>;
  static constexpr bool writable = S.mode == Mode::col;

  MKN_KUL_FN_SIG_ALL constexpr Row const& operator=(value_type const& v) const
    requires writable
  {
    detail::assign_fields(base_(), v);
    return *this;
  }
  MKN_KUL_FN_SIG_ALL constexpr Row const& operator=(Row const& that) const
    requires writable
  {
    return *this = static_cast<value_type>(that);
  }
  MKN_KUL_FN_SIG_ALL constexpr Row& operator=(Row const& that)
    requires writable
  {
    std::as_const(*this) = that;
    return *this;
  }

  MKN_KUL_FN_SIG_ALL constexpr operator value_type() const {
    value_type v{};
    detail::assign_fields(v, base_());
    return v;
  }

  // noexcept: its members column references (a scalar's, a ColumnArray), swapped by value
  MKN_KUL_FN_SIG_ALL friend constexpr void swap(Row const& a, Row const& b) noexcept
    requires writable
  {
    auto const fa = D<S>::fields(a.base_());
    auto const fb = D<S>::fields(b.base_());
    for_N_fold<std::tuple_size_v<std::remove_const_t<decltype(fa)>>>([&](auto... ics) {
      (std::ranges::swap(std::get<decltype(ics)::value>(fa).value,
                         std::get<decltype(ics)::value>(fb).value),
       ...);
    });
  }

 private:
  // fields() of a const Row: its references are the same, only the ColumnArrays are const
  MKN_KUL_FN_SIG_ALL_RET constexpr D<S>& base_() const {
    return const_cast<D<S>&>(static_cast<D<S> const&>(*this));
  }
};

// D's fields in columns, as a zip::Mapping: columns a tuple of each field's column pointers (T*,
//  std::array<T*, N>), in fields() order
template <template <Spec> class D, Spec S = col>
struct ColumnMapper {
  static constexpr std::size_t fields = std::tuple_size_v<detail::fields_t<D>>;
  using value_type = D<val>;
  using reference = Row<D, S>;
  using columns_type = typename detail::columns_tuple<D, S, std::make_index_sequence<fields>>::type;

  columns_type columns{};

  constexpr ColumnMapper() = default;
  MKN_KUL_FN_SIG_ALL constexpr ColumnMapper(columns_type const& c) : columns{c} {}
  // a ccol mapper from a col one
  template <Spec O>
    requires(S.mode == Mode::ccol && O.mode == Mode::col)
  MKN_KUL_FN_SIG_ALL constexpr ColumnMapper(ColumnMapper<D, O> const& that)
      : columns{for_N_fold<fields>([&](auto... ics) {
          return columns_type{to_const_(std::get<decltype(ics)::value>(that.columns))...};
        })} {}

  MKN_KUL_FN_SIG_ALL_RET constexpr reference at(std::ptrdiff_t const i) const {
    return for_N_fold<fields>([&](auto... ics) {
      return reference{D<S>{detail::column_t<D, S, decltype(ics)::value>::at(
          std::get<decltype(ics)::value>(columns), i)...}};
    });
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr value_type value(std::ptrdiff_t const i) const {
    return static_cast<value_type>(at(i));
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto position(std::ptrdiff_t const i) const {
    return detail::column_t<D, S, 0>::first(std::get<0>(columns)) + i;
  }

 private:
  template <typename T>
  MKN_KUL_FN_SIG_ALL static constexpr T const* to_const_(T* const p) {
    return p;
  }
  template <typename T, std::size_t N>
  MKN_KUL_FN_SIG_ALL static constexpr auto to_const_(std::array<T*, N> const& a) {
    return for_N_fold<N>([&](auto... ics) { return std::array<T const*, N>{a[ics]...}; });
  }
};

// the rows of D's columns from row 0
template <template <Spec> class D, Spec S = col>
MKN_KUL_FN_SIG_ALL constexpr auto rows(typename ColumnMapper<D, S>::columns_type const& columns) {
  return zip::Iterator<ColumnMapper<D, S>>{ColumnMapper<D, S>{columns}};
}

}  // namespace mkn::kul::dao

// NOLINTBEGIN(bugprone-std-namespace-modification): the standard permits these for user types
// a Row's common reference with its values (asked of a proxy reference by std::ranges' concepts):
//  the values
template <template <mkn::kul::dao::Spec> class D, mkn::kul::dao::Spec S, template <class> class TQ,
          template <class> class UQ>
struct std::basic_common_reference<mkn::kul::dao::Row<D, S>, D<mkn::kul::dao::val>, TQ, UQ> {
  using type = D<mkn::kul::dao::val>;
};
template <template <mkn::kul::dao::Spec> class D, mkn::kul::dao::Spec S, template <class> class TQ,
          template <class> class UQ>
struct std::basic_common_reference<D<mkn::kul::dao::val>, mkn::kul::dao::Row<D, S>, TQ, UQ> {
  using type = D<mkn::kul::dao::val>;
};
// NOLINTEND(bugprone-std-namespace-modification)

#endif /* MKN_KUL_DAO_COLUMNS_HPP_ */
