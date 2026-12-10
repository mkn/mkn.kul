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
#ifndef MKN_KUL_ZIP_TUPLE_HPP_
#define MKN_KUL_ZIP_TUPLE_HPP_

#include "mkn/kul/for.hpp"
#include "mkn/kul/zip/iterator.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <tuple>
#include <cstddef>
#include <utility>
#include <concepts>
#include <iterator>
#include <type_traits>

// TupleMapping: random access iterators zipped into tuples. zip::make_zip_iterator(zip::make_tuple(
//  its...)) is thrust's interface (thrust::make_zip_iterator, thrust::make_tuple, get<k>), so code
//  templated on it takes either. *it is a Ref: references to the elements at one position,
//  tuple-like (get<k>, structured bindings), written through even as a const Ref, swapped element
//  by element: std:: and std::ranges algorithms (sort, partition) take it

namespace mkn::kul::zip {

template <typename... Ts>
MKN_KUL_FN_SIG_ALL constexpr auto make_tuple(Ts&&... ts) {
  return std::make_tuple(std::forward<Ts>(ts)...);
}

template <typename... Ts>  // the references, eg double&, int&
struct Ref {
  using value_type = std::tuple<std::remove_cvref_t<Ts>...>;

  std::tuple<Ts...> refs;
  // its elements written by assignments: none to a const element
  static constexpr bool writable =
      (std::is_assignable_v<Ts, std::remove_cvref_t<Ts> const&> && ...);
  // moved into, swapped: move only elements too (unique_ptr)
  static constexpr bool movable = (std::is_assignable_v<Ts, std::remove_cvref_t<Ts>&&> && ...);

  MKN_KUL_FN_SIG_ALL constexpr Ref(Ts... ts) : refs{ts...} {}
  Ref(Ref const&) = default;

  // through a const Ref too (std::indirectly_writable): the elements are written
  MKN_KUL_FN_SIG_ALL constexpr Ref const& operator=(value_type const& v) const
    requires writable
  {
    for_N_fold<sizeof...(Ts)>([&](auto... ics) {
      ((std::get<decltype(ics)::value>(refs) = std::get<decltype(ics)::value>(v)), ...);
    });
    return *this;
  }
  MKN_KUL_FN_SIG_ALL constexpr Ref const& operator=(value_type&& v) const
    requires movable
  {
    for_N_fold<sizeof...(Ts)>([&](auto... ics) {
      ((std::get<decltype(ics)::value>(refs) = std::move(std::get<decltype(ics)::value>(v))), ...);
    });
    return *this;
  }
  MKN_KUL_FN_SIG_ALL constexpr Ref const& operator=(Ref const& that) const
    requires writable
  {
    return *this = static_cast<value_type>(that);
  }
  MKN_KUL_FN_SIG_ALL constexpr Ref& operator=(Ref const& that)
    requires writable
  {
    std::as_const(*this) = that;
    return *this;
  }

  MKN_KUL_FN_SIG_ALL constexpr operator value_type() const {
    return std::apply([](auto&... e) { return value_type{e...}; }, refs);
  }

  template <std::size_t k>
  MKN_KUL_FN_SIG_ALL_RET constexpr decltype(auto) get() const {
    return std::get<k>(refs);
  }

  MKN_KUL_FN_SIG_ALL friend constexpr void swap(Ref const& a, Ref const& b) noexcept(
      (std::is_nothrow_swappable_v<Ts> && ...))
    requires movable
  {
    for_N_fold<sizeof...(Ts)>([&](auto... ics) {
      (std::ranges::swap(std::get<decltype(ics)::value>(a.refs),
                         std::get<decltype(ics)::value>(b.refs)),
       ...);
    });
  }
};

template <std::size_t k, typename... Ts>
MKN_KUL_FN_SIG_ALL constexpr decltype(auto) get(Ref<Ts...> const& r) {
  return std::get<k>(r.refs);
}

// random access iterators (eg pointers) zipped into tuples
template <typename... Its>
struct TupleMapping {
  using value_type = std::tuple<std::iter_value_t<Its>...>;
  using reference = Ref<std::iter_reference_t<Its>...>;

  std::tuple<Its...> its;

  constexpr TupleMapping() = default;
  MKN_KUL_FN_SIG_ALL constexpr TupleMapping(std::tuple<Its...> t) : its{t} {}
  // from iterators that convert, eg T* to T const*
  template <typename... Os>
    requires(sizeof...(Os) == sizeof...(Its) && (std::convertible_to<Os, Its> && ...) &&
             !(std::same_as<Os, Its> && ...))
  MKN_KUL_FN_SIG_ALL constexpr TupleMapping(TupleMapping<Os...> const& that) : its{that.its} {}

  MKN_KUL_FN_SIG_ALL_RET constexpr reference at(std::ptrdiff_t const i) const {
    return std::apply([&](auto const&... it) { return reference{it[i]...}; }, its);
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr value_type value(std::ptrdiff_t const i) const {
    return std::apply([&](auto const&... it) { return value_type{std::move(it[i])...}; }, its);
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr auto position(std::ptrdiff_t const i) const {
    return std::get<0>(its) + i;
  }
};

template <typename... Its>
MKN_KUL_FN_SIG_ALL constexpr auto make_zip_iterator(std::tuple<Its...> its) {
  return Iterator<TupleMapping<Its...>>{TupleMapping<Its...>{its}};
}
template <typename... Its>
  requires(sizeof...(Its) > 1)
MKN_KUL_FN_SIG_ALL constexpr auto make_zip_iterator(Its... its) {
  return make_zip_iterator(std::tuple<Its...>{its...});
}

}  // namespace mkn::kul::zip

// NOLINTBEGIN(bugprone-std-namespace-modification): the standard permits these for user types
// a Ref is tuple-like (structured bindings); its common reference with its values (asked of a
//  proxy reference by std::ranges' concepts) the values
template <typename... Ts>
struct std::tuple_size<mkn::kul::zip::Ref<Ts...>>
    : std::integral_constant<std::size_t, sizeof...(Ts)> {};
template <std::size_t k, typename... Ts>
struct std::tuple_element<k, mkn::kul::zip::Ref<Ts...>> {
  using type = std::tuple_element_t<k, std::tuple<Ts...>>;
};
template <typename... Ts, typename... Us, template <class> class TQ, template <class> class UQ>
  requires(sizeof...(Ts) == sizeof...(Us))
struct std::basic_common_reference<mkn::kul::zip::Ref<Ts...>, std::tuple<Us...>, TQ, UQ> {
  using type = typename mkn::kul::zip::Ref<Ts...>::value_type;
};
template <typename... Ts, typename... Us, template <class> class TQ, template <class> class UQ>
  requires(sizeof...(Ts) == sizeof...(Us))
struct std::basic_common_reference<std::tuple<Us...>, mkn::kul::zip::Ref<Ts...>, TQ, UQ> {
  using type = typename mkn::kul::zip::Ref<Ts...>::value_type;
};
// NOLINTEND(bugprone-std-namespace-modification)

#endif /* MKN_KUL_ZIP_TUPLE_HPP_ */
