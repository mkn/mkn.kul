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
#ifndef MKN_KUL_TUPLE_HPP_
#define MKN_KUL_TUPLE_HPP_

#include "mkn/kul/for.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <string>
#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>
#include <iterator>

namespace mkn {
namespace kul {

template <std::size_t N, typename T>
struct Pointer {
  static constexpr std::size_t INDEX = N;
  T* p = nullptr;
};

template <typename Tuple>
struct PointersApply {
  PointersApply(Tuple& t) : tuple{t} {}

  template <std::size_t i>
  auto operator()() {
    auto t = std::get<i>(tuple);
    using T = decltype(t);
    if constexpr (std::is_pointer<T>::value)
      return Pointer<i, std::remove_pointer_t<std::decay_t<T>>>{t};
    else
      return Pointer<i, std::decay_t<T>>{&t};
  }

  Tuple& tuple;
};

template <typename... Pointers>
struct PointerContainer : public Pointers... {
  PointerContainer(Pointers&... args) : Pointers(std::forward<Pointers>(args))... {}
};

template <typename... Args>
auto _make_pointer_container(std::tuple<Args...>&& t) {
  return std::make_from_tuple<PointerContainer<Args...>>(t);
}

template <typename... Refs>
auto make_pointer_container(Refs&&... args) {
  auto tuple = std::forward_as_tuple(args...);
  constexpr std::size_t size = std::tuple_size<decltype(tuple)>::value;
  return _make_pointer_container(apply_N<size>(PointersApply{tuple}));
}

template <typename T>
struct ApplySingleTupleValue {
  constexpr ApplySingleTupleValue(T t_) : t{t_} {}
  template <std::size_t i>
  constexpr auto operator()() {
    return t;
  }
  T t;
};

template <typename T, std::size_t Size>
constexpr auto tuple_from(T t) {
  return apply_N<Size>(ApplySingleTupleValue{t});
}

// func(element) for each element of tuple
template <typename Tuple, typename Func>
MKN_KUL_FN_SIG_ALL void apply(Tuple tuple, Func func) {
  std::apply([&](auto&... args) { (func(args), ...); }, tuple);
}

// a tuple of references to the elements of arr
template <typename T, std::size_t S>
auto constexpr as_tuple(std::array<T, S> const& arr) {
  return for_N<S, for_N_R_mode::forward_tuple>([&](auto i) -> auto& { return arr[i]; });
}

template <typename Tuple, std::size_t... Is>
constexpr auto named_pair_seq_(Tuple, std::index_sequence<Is...> const&&)
    -> decltype(std::make_tuple(
        (Is, std::declval<std::pair<std::string, std::tuple_element_t<Is, Tuple>>>())...));

template <typename... Args>
auto constexpr named_pair_seq()
    -> decltype(named_pair_seq_(std::tuple<Args...>{},
                                std::make_index_sequence<sizeof...(Args)>{}));

// std::tuple<std::pair<std::string, Args>...>
template <typename... Args>
using NamedTuple = decltype(named_pair_seq<Args...>());

template <typename... Pairs>
auto make_named_tuple(Pairs&&... pairs) {
  return std::make_tuple(pairs...);
}

}  // namespace kul
}  // namespace mkn

#endif /* MKN_KUL_TUPLE_HPP_ */
