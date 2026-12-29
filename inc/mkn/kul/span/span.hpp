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
#ifndef MKN_KUL_SPAN_SPAN_HPP_
#define MKN_KUL_SPAN_SPAN_HPP_

// Span: a view of contiguous values. owned_span: one over memory something keeps alive (an
//  allocation of its own, or memory owned elsewhere)

#include "mkn/kul/decltype.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <memory>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace mkn::kul {

template <typename T, typename data_fn = void, typename size_fn = void>
struct is_span_like : std::false_type {};

template <typename T>
struct is_span_like<T, func::check<decltype(std::declval<T>().data())>,
                    func::check<decltype(std::declval<T>().size())>> : std::true_type {};

template <typename T>
auto constexpr is_span_like_v = is_span_like<T>::value;

template <typename T, typename Size_t = std::size_t>
class Span {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");

 public:
  using value_type = std::decay_t<T>;

  Span() = default;
  MKN_KUL_FN_SIG_ALL Span(T* ptr_, Size_t s_) : ptr{ptr_}, s{s_} {}
  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  Span(C& c) : Span{c.data(), static_cast<Size_t>(c.size())} {}

  // a view: its constness is its own, not its elements' (as std::span), Span<T const> for read only
  MKN_KUL_FN_SIG_ALL_RET T& operator[](Size_t i) const { return ptr[i]; }
  MKN_KUL_FN_SIG_ALL_RET T* data() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET T* begin() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET T* end() const { return ptr + s; }
  MKN_KUL_FN_SIG_ALL_RET Size_t const& size() const { return s; }

  // the span pointed elsewhere, or its size changed (e.g. values appended past it)
  MKN_KUL_FN_SIG_ALL void set_data(T* const ptr_) { ptr = ptr_; }
  MKN_KUL_FN_SIG_ALL void set_size(Size_t const s_) { s = s_; }
  // the size's address, for atomic updates (e.g. a device kernel appending)
  MKN_KUL_FN_SIG_ALL_RET Size_t* size_address() { return &s; }

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  void reset(C& c) {
    ptr = c.data();
    s = c.size();
  }

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  auto& operator=(C& c) {
    reset(c);
    return *this;
  }

 private:
  T* ptr = nullptr;
  Size_t s = 0;
};

// whether a and b share any byte of memory (an empty span shares none): spans anywhere, compared as
//  addresses, element types free to differ (T and T const)
template <typename T0, typename S0, typename T1, typename S1>
bool overlap(Span<T0, S0> const& a, Span<T1, S1> const& b) {
  if (a.size() == 0 || b.size() == 0) return false;
  auto const a0 = reinterpret_cast<std::uintptr_t>(a.data());
  auto const b0 = reinterpret_cast<std::uintptr_t>(b.data());
  auto const a1 = a0 + static_cast<std::uintptr_t>(a.size()) * sizeof(T0);
  auto const b1 = b0 + static_cast<std::uintptr_t>(b.size()) * sizeof(T1);
  return a0 < b1 && b0 < a1;
}

// span's values read only: a Span<T const> over them
template <typename T, typename Size_t>
  requires(!std::is_const_v<T>)
MKN_KUL_FN_SIG_ALL_RET Span<T const, Size_t> as_const(Span<T, Size_t> const& span) {
  return {span.data(), span.size()};
}

// a Span of c's elements as c.data() gives them (const kept)
template <typename Container, typename Size_t = std::size_t>
auto to_span(Container& c) {
  static_assert(is_span_like_v<Container>, "Container is not Span-able");
  using T = std::remove_pointer_t<decltype(c.data())>;
  return Span<T, Size_t>{c.data(), static_cast<Size_t>(c.size())};
}

// a Span over owner's values, owner kept alive by the shared_ptr: an allocation (a std::vector) or
//  a handle on memory owned elsewhere, the caller sees a Span either way
template <typename T, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<Span<T, Size_t>> owned_span(Owner owner) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  struct Held {
    Owner owner;
    Span<T, Size_t> span;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  held->span = Span<T, Size_t>{held->owner.data(), static_cast<Size_t>(held->owner.size())};
  return {held, &held->span};  // shares held, points at its span
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_SPAN_HPP_ */
