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
#ifndef MKN_KUL_ZIP_ITERATOR_HPP_
#define MKN_KUL_ZIP_ITERATOR_HPP_

#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <compare>  // IWYU pragma: keep (operator<=>'s result)
#include <cstddef>
#include <concepts>
#include <iterator>

// zip::Iterator<Mapping>: positions only, an index into a mapping that says what an element is:
//   mapping.at(i)        the reference at i (a proxy: assignable from value_type, swappable)
//   mapping.value(i)     the value at i, moved out (iter_move)
//   mapping.position(i)  where i is, comparable and subtracted (eg its first column's pointer):
//                        iterators over the same sequences meet whatever index they started at
// A mapping is copied by value (a kernel's capture: pointers, no container): zip/tuple.hpp's
//  TupleMapping zips iterators into tuples, dao/columns.hpp's ColumnMapper a DAO's columns

namespace mkn::kul::zip {

template <typename M>
concept Mapping = requires(M const m, std::ptrdiff_t i) {
  typename M::value_type;
  typename M::reference;
  { m.at(i) } -> std::same_as<typename M::reference>;
  { m.value(i) } -> std::same_as<typename M::value_type>;
  m.position(i);
};

template <Mapping M>
struct Iterator {
  using iterator_concept = std::random_access_iterator_tag;
  using iterator_category = std::random_access_iterator_tag;
  using difference_type = std::ptrdiff_t;
  using value_type = typename M::value_type;
  using reference = typename M::reference;

  M map{};
  difference_type i = 0;

  constexpr Iterator() = default;
  MKN_KUL_FN_SIG_ALL constexpr Iterator(M m, difference_type const at = 0) : map{m}, i{at} {}
  // from a mapping that converts, eg one over T* to one over T const*
  template <typename O>
    requires(!std::same_as<O, M> && std::convertible_to<O, M>)
  MKN_KUL_FN_SIG_ALL constexpr Iterator(Iterator<O> const& that) : map{that.map}, i{that.i} {}

  MKN_KUL_FN_SIG_ALL constexpr reference operator*() const { return map.at(i); }
  MKN_KUL_FN_SIG_ALL constexpr reference operator[](difference_type const n) const {
    return map.at(i + n);
  }

  MKN_KUL_FN_SIG_ALL constexpr Iterator& operator+=(difference_type const n) {
    i += n;
    return *this;
  }
  MKN_KUL_FN_SIG_ALL constexpr Iterator& operator-=(difference_type const n) {
    i -= n;
    return *this;
  }
  MKN_KUL_FN_SIG_ALL constexpr Iterator& operator++() { return *this += 1; }
  MKN_KUL_FN_SIG_ALL constexpr Iterator& operator--() { return *this -= 1; }
  MKN_KUL_FN_SIG_ALL constexpr Iterator operator++(int) {
    auto const was = *this;
    ++*this;
    return was;
  }
  MKN_KUL_FN_SIG_ALL constexpr Iterator operator--(int) {
    auto const was = *this;
    --*this;
    return was;
  }
  MKN_KUL_FN_SIG_ALL friend constexpr Iterator operator+(Iterator it, difference_type const n) {
    return it += n;
  }
  MKN_KUL_FN_SIG_ALL friend constexpr Iterator operator+(difference_type const n, Iterator it) {
    return it += n;
  }
  MKN_KUL_FN_SIG_ALL friend constexpr Iterator operator-(Iterator it, difference_type const n) {
    return it -= n;
  }
  // by position: with any iterator over the same sequences, eg one over T const*
  template <typename O>
  MKN_KUL_FN_SIG_ALL friend constexpr difference_type operator-(Iterator const& a,
                                                                Iterator<O> const& b) {
    return a.map.position(a.i) - b.map.position(b.i);
  }
  template <typename O>
  MKN_KUL_FN_SIG_ALL friend constexpr bool operator==(Iterator const& a, Iterator<O> const& b) {
    return a.map.position(a.i) == b.map.position(b.i);
  }
  template <typename O>
  MKN_KUL_FN_SIG_ALL friend constexpr auto operator<=>(Iterator const& a, Iterator<O> const& b) {
    return a.map.position(a.i) <=> b.map.position(b.i);
  }

  // std::ranges: the values moved out, swaps through the references
  MKN_KUL_FN_SIG_ALL friend constexpr value_type iter_move(Iterator const& it) {
    return it.map.value(it.i);
  }
  MKN_KUL_FN_SIG_ALL friend constexpr void iter_swap(Iterator const& a, Iterator const& b) noexcept(
      noexcept(std::ranges::swap(*a, *b)))
    requires reference::writable
  {
    std::ranges::swap(*a, *b);
  }
};

template <Mapping M>
MKN_KUL_FN_SIG_ALL constexpr auto make_iterator(M const& map, std::ptrdiff_t const at = 0) {
  return Iterator<M>{map, at};
}

}  // namespace mkn::kul::zip

#endif /* MKN_KUL_ZIP_ITERATOR_HPP_ */
