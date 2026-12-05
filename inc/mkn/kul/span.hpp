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
//  memory owned elsewhere), one block carved into spans for the set. NestedSpanSet: a tree of spans
//  over one block (NestedSpanLayout), owned_nested_span_set its owning form

#include "mkn/kul/decltype.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <string>
#include <vector>
#include <memory>
#include <cstddef>
#include <cstdint>
#include <limits>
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

  // a view: its constness is its own, not its elements' (as std::span), Span<T const> for read only
  MKN_KUL_FN_SIG_ALL_RET T& operator[](SIZE i) const { return ptr[i]; }
  MKN_KUL_FN_SIG_ALL_RET T* data() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET T* begin() const { return ptr; }
  MKN_KUL_FN_SIG_ALL_RET T* end() const { return ptr + s; }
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
template <typename T, typename SIZE>
  requires(!std::is_const_v<T>)
MKN_KUL_FN_SIG_ALL_RET Span<T const, SIZE> as_const(Span<T, SIZE> const& span) {
  return {span.data(), span.size()};
}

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

// a tree of spans over one block, depth levels, the leaves the last: each leaf at an offset aligned
//  to align values, after the previous; a node the span from its first leaf's start to its last's
//  end. The layout alone, no memory: NestedSpanSet views memory through it, one layout any block
template <std::size_t depth, typename SIZE = size_t>
class NestedSpanLayout {
  static_assert(depth >= 1, "NestedSpanLayout: at least the leaves");

 public:
  // fanout[l][i]: the number of children (level l + 1) of node i of level l, in order; leaves:
  //  each leaf's size
  NestedSpanLayout(std::array<std::vector<SIZE>, depth - 1> const& fanout,
                   std::vector<SIZE> const& leaves, SIZE const align = 1)
      : m_leaf_offsets(leaves.size()), m_leaf_sizes{leaves} {
    if (align == 0) throw std::invalid_argument("NestedSpanLayout: align 0");
    // in std::size_t, each offset and the last leaf's end within SIZE: no layout wraps
    auto const limit = static_cast<std::size_t>((std::numeric_limits<SIZE>::max)());
    auto const overflow = [] {
      throw std::overflow_error("NestedSpanLayout: offsets past SIZE's values");
    };
    std::size_t const a = static_cast<std::size_t>(align);
    std::size_t at = 0, end = 0;
    for (std::size_t i = 0; i < leaves.size(); i++) {
      if (i > 0) {
        auto const pad = (a - end % a) % a;
        if (pad > limit - end) overflow();
        at = end + pad;
      }
      auto const n = static_cast<std::size_t>(leaves[i]);
      if (n > limit - at) overflow();
      m_leaf_offsets[i] = static_cast<SIZE>(at);
      end = at + n;
    }
    m_size = static_cast<SIZE>(end);

    // bottom up: a node's children's range, then its leaves' range
    std::vector<std::size_t> below(leaves.size() + 1);  // the level below's leaf ranges
    for (std::size_t i = 0; i <= leaves.size(); i++) below[i] = i;
    m_leaf_first[depth - 1] = below;
    for (std::size_t l = depth - 1; l-- > 0;) {
      auto const& counts = fanout[l];
      std::vector<std::size_t> first(counts.size() + 1, 0), leaf_first(counts.size() + 1, 0);
      auto const n_below = below.size() - 1;
      for (std::size_t i = 0; i < counts.size(); i++) {
        if (static_cast<std::size_t>(counts[i]) > n_below - first[i])  // no sum past them
          throw std::invalid_argument("NestedSpanLayout: fanout of level " + std::to_string(l) +
                                      " past the level below");
        first[i + 1] = first[i] + static_cast<std::size_t>(counts[i]);
      }
      if (first.back() != n_below)
        throw std::invalid_argument("NestedSpanLayout: fanout of level " + std::to_string(l) +
                                    " does not cover the level below");
      for (std::size_t i = 0; i <= counts.size(); i++) leaf_first[i] = below[first[i]];
      m_first[l] = std::move(first);
      m_leaf_first[l] = leaf_first;
      below = std::move(leaf_first);
    }
  }

  // the nodes of level l, node i's children (level l + 1) as [first, last)
  std::size_t nodes(std::size_t const l) const { return m_leaf_first[l].size() - 1; }
  std::pair<std::size_t, std::size_t> children(std::size_t const l, std::size_t const i) const {
    return {m_first[l][i], m_first[l][i + 1]};
  }

  // node i of level l: its offset in the block and its values (empty: where its leaves would be)
  SIZE offset(std::size_t const l, std::size_t const i) const {
    auto const lo = m_leaf_first[l][i];
    return lo < m_leaf_offsets.size() ? m_leaf_offsets[lo] : m_size;
  }
  SIZE size(std::size_t const l, std::size_t const i) const {
    auto const lo = m_leaf_first[l][i], hi = m_leaf_first[l][i + 1];
    return hi == lo ? 0 : m_leaf_offsets[hi - 1] + m_leaf_sizes[hi - 1] - m_leaf_offsets[lo];
  }

  // the block's values the layout takes: the last leaf's end
  SIZE size() const { return m_size; }

 private:
  std::array<std::vector<std::size_t>, depth - 1> m_first{};   // per level, CSR over the next
  std::array<std::vector<std::size_t>, depth> m_leaf_first{};  // per level, CSR over the leaves
  std::vector<SIZE> m_leaf_offsets, m_leaf_sizes;
  SIZE m_size = 0;
};

// a NestedSpanLayout over memory owning none of it: base the block's first value
template <typename T, std::size_t depth, typename SIZE = size_t>
class NestedSpanSet {
 public:
  using value_type = T;
  using span_type = Span<T, SIZE>;
  using layout_type = NestedSpanLayout<depth, SIZE>;

  NestedSpanSet() = default;
  NestedSpanSet(T* const base, std::shared_ptr<layout_type const> layout)
      : m_base{base}, m_layout{std::move(layout)} {}

  // node i of level l
  span_type span(std::size_t const l, std::size_t const i) const {
    return {m_base + m_layout->offset(l, i), m_layout->size(l, i)};
  }
  // the node down a path: i0 a node of level 0, then each index a child of the one before
  template <typename... I>
  span_type at(I const... path) const {
    static_assert(sizeof...(I) >= 1 && sizeof...(I) <= depth, "NestedSpanSet::at: path length");
    std::size_t l = 0, i = 0;
    bool first = true;
    ((first ? (first = false, i = static_cast<std::size_t>(path))
            : (i = m_layout->children(l++, i).first + static_cast<std::size_t>(path))),
     ...);
    return span(l, i);
  }

  T* data() const { return m_base; }
  layout_type const& layout() const { return *m_layout; }
  SIZE size() const { return m_layout->size(); }  // the values the layout takes

  // the same layout over other memory (e.g. a block's copy)
  NestedSpanSet over(T* const base) const { return {base, m_layout}; }

 private:
  T* m_base = nullptr;
  std::shared_ptr<layout_type const> m_layout;
};

// a NestedSpanSet over owner's values, owner kept alive by the shared_ptr: an allocation (a
//  std::vector, any allocator) or a handle on memory owned elsewhere
template <typename T, std::size_t depth, typename SIZE = size_t, typename Owner>
std::shared_ptr<NestedSpanSet<T, depth, SIZE>> owned_nested_span_set(
    Owner owner, std::shared_ptr<NestedSpanLayout<depth, SIZE> const> layout) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  if (static_cast<std::size_t>(layout->size()) > static_cast<std::size_t>(owner.size()))
    throw std::out_of_range("owned_nested_span_set: the layout exceeds the owner");
  struct Held {
    Owner owner;
    NestedSpanSet<T, depth, SIZE> set;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  held->set = NestedSpanSet<T, depth, SIZE>{held->owner.data(), std::move(layout)};
  return {held, &held->set};  // shares held, points at its set
}

}  // namespace kul
}  // namespace mkn

#endif /* MKN_KUL_SPAN_HPP_ */
