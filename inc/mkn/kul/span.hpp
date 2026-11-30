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
#ifndef MKN_KUL_SPAN_HPP_
#define MKN_KUL_SPAN_HPP_

// Span: a view of contiguous values. SpanSet: a view of spans anywhere in memory. owned_span,
//  owned_span_set: shared views of memory something keeps alive (an allocation of their own, or
//  memory owned elsewhere), one block carved into spans for the set

#include "mkn/kul/decltype.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <vector>
#include <memory>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace mkn {
namespace kul {

template <typename T, typename data_fn = void, typename size_fn = void>
struct is_span_like : std::false_type {};

template <typename T>
struct is_span_like<T, func::check<decltype(std::declval<T>().data())>,
                    func::check<decltype(std::declval<T>().size())>> : std::true_type {};

template <typename T>
auto constexpr is_span_like_v = is_span_like<T>::value;

template <typename T, typename SIZE = size_t>
class Span {
 public:
  using value_type = std::decay_t<T>;

  Span() = default;
  MKN_KUL_FN_SIG_ALL Span(T* ptr_, SIZE s_) : ptr{ptr_}, s{s_} {}
  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  Span(C& c) : Span{c.data(), static_cast<SIZE>(c.size())} {}

  MKN_KUL_FN_SIG_ALL_RET auto& operator[](SIZE i) { return ptr[i]; }
  MKN_KUL_FN_SIG_ALL_RET auto const& operator[](SIZE i) const { return ptr[i]; }
  MKN_KUL_FN_SIG_ALL_RET auto data() { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET auto data() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET T const* cdata() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET auto begin() { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET auto begin() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET auto end() { return ptr + s; }
  MKN_KUL_FN_SIG_ALL_RET auto end() const { return ptr + s; }
  MKN_KUL_FN_SIG_ALL_RET SIZE const& size() const { return s; }

  // the span pointed elsewhere, or its size changed (e.g. values appended past it)
  MKN_KUL_FN_SIG_ALL void set_data(T* const ptr_) { ptr = ptr_; }
  MKN_KUL_FN_SIG_ALL void set_size(SIZE const s_) { s = s_; }
  // the size's address, for atomic updates (e.g. a device kernel appending)
  MKN_KUL_FN_SIG_ALL_RET SIZE* size_address() { return &s; }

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
  SIZE s = 0;
};

// a Span of c's elements as c.data() gives them (const kept)
template <typename Container, typename SIZE = size_t>
auto to_span(Container& c) {
  static_assert(is_span_like_v<Container>, "Container is not Span-able");
  using T = std::remove_pointer_t<decltype(c.data())>;
  return Span<T, SIZE>{c.data(), static_cast<SIZE>(c.size())};
}

// a Span over owner's values, owner kept alive by the shared_ptr: an allocation (a std::vector) or
//  a handle on memory owned elsewhere, the caller sees a Span either way
template <typename T, typename SIZE = size_t, typename Owner>
std::shared_ptr<Span<T, SIZE>> owned_span(Owner owner) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  struct Held {
    Owner owner;
    Span<T, SIZE> span;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  held->span = Span<T, SIZE>{held->owner.data(), static_cast<SIZE>(held->owner.size())};
  return {held, &held->span};  // shares held, points at its span
}

// spans anywhere in memory, owning none of it
template <typename T, typename SIZE = size_t>
class SpanSet {
 public:
  using value_type = T;
  using span_type = Span<T, SIZE>;

  SpanSet() = default;
  SpanSet(std::vector<span_type> spans) : m_spans{std::move(spans)} {
    for (auto const& span : m_spans) m_size += span.size();
  }

  void push_back(span_type const span) {  // a copy: one of this set's spans stays valid
    m_spans.push_back(span);
    m_size += span.size();
  }

  span_type operator[](std::size_t i) const { return m_spans[i]; }

  auto begin() const { return m_spans.begin(); }
  auto end() const { return m_spans.end(); }

  // the values of every span
  SIZE const& size() const { return m_size; }
  std::size_t spans() const { return m_spans.size(); }

 private:
  std::vector<span_type> m_spans;
  SIZE m_size = 0;
};

// spans of sizes in turn over owner's values (one block, carved), owner kept alive by the
//  shared_ptr: an allocation (a std::vector, any allocator) or a handle on memory owned elsewhere
template <typename T, typename SIZE = size_t, typename Owner>
std::shared_ptr<SpanSet<T, SIZE>> owned_span_set(Owner owner, std::vector<SIZE> const& sizes) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  struct Held {
    Owner owner;
    SpanSet<T, SIZE> set;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  auto* at = held->owner.data();
  std::size_t left = held->owner.size();  // counted: no pointer past the owner's end
  for (auto const size : sizes) {
    if (static_cast<std::size_t>(size) > left)
      throw std::out_of_range("owned_span_set: the sizes exceed the owner");
    held->set.push_back(Span<T, SIZE>{at, size});
    at += size;
    left -= static_cast<std::size_t>(size);
  }
  return {held, &held->set};  // shares held, points at its set
}

}  // namespace kul
}  // namespace mkn

#endif /* MKN_KUL_SPAN_HPP_ */
