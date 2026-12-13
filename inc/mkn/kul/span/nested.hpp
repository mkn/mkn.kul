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
#ifndef MKN_KUL_SPAN_NESTED_HPP_
#define MKN_KUL_SPAN_NESTED_HPP_

// NestedSpanSet: a tree of spans (NestedSpanLayout) over one block, or a block per top level node
//  (e.g. a patch's or a tile's own allocation), owned_nested_span_set its owning form.
//  NestedSpanLeaves: its leaves as plain pointers into memory the caller keeps (kernels' captures)

#include "mkn/kul/span/span.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <limits>
#include <memory>
#include <vector>
#include <cstddef>
#include <utility>
#include <stdexcept>
#include <string>

namespace mkn::kul {

// a tree of spans over one block, depth levels, the leaves the last: each leaf at an offset aligned
//  to align values, after the previous; a node the span from its first leaf's start to its last's
//  end. The layout alone, no memory: NestedSpanSet views memory through it, one layout any block
template <std::size_t depth, typename Size_t = std::size_t>
class NestedSpanLayout {
  static_assert(depth >= 1, "NestedSpanLayout: at least the leaves");

 public:
  // fanout[l][i]: the number of children (level l + 1) of node i of level l, in order; leaves:
  //  each leaf's size
  NestedSpanLayout(std::array<std::vector<Size_t>, depth - 1> const& fanout,
                   std::vector<Size_t> const& leaves, Size_t const align = 1)
      : m_leaf_offsets(leaves.size()), m_leaf_sizes{leaves} {
    if (align == 0) throw std::invalid_argument("NestedSpanLayout: align 0");
    // in std::size_t, each offset and the last leaf's end within Size_t: no layout wraps
    auto const limit = static_cast<std::size_t>((std::numeric_limits<Size_t>::max)());
    auto const overflow = [] {
      throw std::overflow_error("NestedSpanLayout: offsets past Size_t's values");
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
      m_leaf_offsets[i] = static_cast<Size_t>(at);
      end = at + n;
    }
    m_size = static_cast<Size_t>(end);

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

    // top down: each node's top level node, then each leaf's offset from that node's
    m_group[0].resize(nodes(0));
    for (std::size_t g = 0; g < nodes(0); g++) m_group[0][g] = g;
    for (std::size_t l = 1; l < depth; l++) {
      m_group[l].resize(nodes(l));
      for (std::size_t i = 0; i < nodes(l - 1); i++) {
        auto const [lo, hi] = children(l - 1, i);
        for (std::size_t c = lo; c < hi; c++) m_group[l][c] = m_group[l - 1][i];
      }
    }
    m_leaf_in_group.resize(leaves.size());
    for (std::size_t j = 0; j < leaves.size(); j++)
      m_leaf_in_group[j] = m_leaf_offsets[j] - offset(0, m_group[depth - 1][j]);
  }

  // the nodes of level l, node i's children (level l + 1) as [first, last)
  MKN_KUL_FN_SIG_ALL_RET std::size_t nodes(std::size_t const l) const {
    return m_leaf_first[l].size() - 1;
  }
  MKN_KUL_FN_SIG_ALL_RET std::pair<std::size_t, std::size_t> children(std::size_t const l,
                                                                      std::size_t const i) const {
    return {m_first[l][i], m_first[l][i + 1]};
  }

  // node i of level l: its offset in the block and its values (empty: where its leaves would be)
  MKN_KUL_FN_SIG_ALL_RET Size_t offset(std::size_t const l, std::size_t const i) const {
    auto const lo = m_leaf_first[l][i];
    return lo < m_leaf_offsets.size() ? m_leaf_offsets[lo] : m_size;
  }
  MKN_KUL_FN_SIG_ALL_RET Size_t size(std::size_t const l, std::size_t const i) const {
    auto const lo = m_leaf_first[l][i], hi = m_leaf_first[l][i + 1];
    return hi == lo ? 0 : m_leaf_offsets[hi - 1] + m_leaf_sizes[hi - 1] - m_leaf_offsets[lo];
  }

  // the block's values the layout takes: the last leaf's end
  MKN_KUL_FN_SIG_ALL_RET Size_t size() const { return m_size; }

  // node i of level l: its top level node, and its offset from that node's (a block per top level
  //  node: its offset in its block)
  MKN_KUL_FN_SIG_ALL_RET std::size_t group(std::size_t const l, std::size_t const i) const {
    return m_group[l][i];
  }
  MKN_KUL_FN_SIG_ALL_RET Size_t offset_in_group(std::size_t const l, std::size_t const i) const {
    return offset(l, i) - offset(0, group(l, i));
  }

  // per leaf: its top level node, its offset from that node's, its values
  MKN_KUL_FN_SIG_ALL_RET std::size_t const* leaf_groups() const {
    return m_group[depth - 1].data();
  }
  MKN_KUL_FN_SIG_ALL_RET Size_t const* leaf_offsets_in_group() const {
    return m_leaf_in_group.data();
  }
  MKN_KUL_FN_SIG_ALL_RET Size_t const* leaf_sizes() const { return m_leaf_sizes.data(); }

 private:
  std::array<std::vector<std::size_t>, depth - 1> m_first{};   // per level, CSR over the next
  std::array<std::vector<std::size_t>, depth> m_leaf_first{};  // per level, CSR over the leaves
  std::array<std::vector<std::size_t>, depth> m_group{};       // per level, each node's top one
  std::vector<Size_t> m_leaf_offsets, m_leaf_sizes, m_leaf_in_group;
  Size_t m_size = 0;
};

// the leaves of a nested span set, trivially copyable: pointers into memory the caller keeps (a
//  NestedSpanSet's layout and bases, or arrays of its own, e.g. in device memory, refilled as the
//  leaves change), nothing allocated. One block (bases null): leaf i at base + offsets[i] * scale;
//  else a block per top level node, leaf i at bases[groups[i]] + offsets[i] * scale. Offsets and
//  sizes count items of scale values (e.g. an item's bytes over a byte column)
template <typename T, typename Size_t = std::size_t>
struct NestedSpanLeaves {
  using value_type = T;
  using span_type = Span<T, Size_t>;

  T* base = nullptr;
  T* const* bases = nullptr;
  std::size_t const* groups = nullptr;
  Size_t const* offsets = nullptr;
  Size_t const* sizes = nullptr;
  std::size_t leaves = 0;
  Size_t scale = 1;

  MKN_KUL_FN_SIG_ALL_RET span_type operator[](std::size_t const i) const {
    return {(bases ? bases[groups[i]] : base) + offsets[i] * scale,
            static_cast<Size_t>(sizes[i] * scale)};
  }
  MKN_KUL_FN_SIG_ALL_RET std::size_t size() const { return leaves; }
};

// a NestedSpanLayout over memory owning none of it: one block (base its first value), or a block
//  per top level node (bases, each its node's first value, the node's own at their offsets in it)
template <typename T, std::size_t depth, typename Size_t = std::size_t>
class NestedSpanSet {
 public:
  using value_type = T;
  using span_type = Span<T, Size_t>;
  using layout_type = NestedSpanLayout<depth, Size_t>;
  using leaves_type = NestedSpanLeaves<T, Size_t>;

  NestedSpanSet() = default;
  NestedSpanSet(T* const base, std::shared_ptr<layout_type const> layout)
      : m_base{base}, m_layout{std::move(layout)} {
    m_bases.resize(m_layout->nodes(0));
    for (std::size_t g = 0; g < m_bases.size(); g++) m_bases[g] = base + m_layout->offset(0, g);
  }
  // a braced lone pointer ({p}) is the one block constructor's base: pass a vector for one node
  NestedSpanSet(std::vector<T*> bases, std::shared_ptr<layout_type const> layout)
      : m_one_block{false}, m_bases{std::move(bases)}, m_layout{std::move(layout)} {
    if (m_bases.size() != m_layout->nodes(0))
      throw std::invalid_argument("NestedSpanSet: one base per top level node");
  }

  // node i of level l
  MKN_KUL_FN_SIG_ALL_RET span_type span(std::size_t const l, std::size_t const i) const {
    return {m_bases[m_layout->group(l, i)] + m_layout->offset_in_group(l, i), m_layout->size(l, i)};
  }
  // its leaves over its layout's arrays and its bases: valid while both are
  MKN_KUL_FN_SIG_ALL_RET leaves_type leaves() const {
    return {nullptr,
            m_bases.data(),
            m_layout->leaf_groups(),
            m_layout->leaf_offsets_in_group(),
            m_layout->leaf_sizes(),
            m_layout->nodes(depth - 1)};
  }
  // the node down a path: i0 a node of level 0, then each index a child of the one before
  template <typename... I>
  MKN_KUL_FN_SIG_ALL_RET span_type at(I const... path) const {
    static_assert(sizeof...(I) >= 1 && sizeof...(I) <= depth, "NestedSpanSet::at: path length");
    std::size_t l = 0, i = 0;
    bool first = true;
    ((first ? (first = false, i = static_cast<std::size_t>(path))
            : (i = m_layout->children(l++, i).first + static_cast<std::size_t>(path))),
     ...);
    return span(l, i);
  }

  // the block: a block per top level node is no one span (data() of such a set throws, so a span
  //  of it, e.g. Span{set}, cannot reach past the first block)
  MKN_KUL_FN_SIG_RET T* data() const {
    if (!m_one_block)
      throw std::logic_error("NestedSpanSet: a block per top level node, no one block");
    return m_base;
  }
  MKN_KUL_FN_SIG_ALL_RET layout_type const& layout() const { return *m_layout; }
  MKN_KUL_FN_SIG_ALL_RET Size_t size() const {
    return m_layout->size();
  }  // the values the layout takes

  // the same layout over other memory (e.g. a block's copy), one block
  NestedSpanSet over(T* const base) const { return {base, m_layout}; }

 private:
  T* m_base = nullptr;
  bool m_one_block = true;  // false: a block per top level node
  std::vector<T*> m_bases;  // per top level node
  std::shared_ptr<layout_type const> m_layout;
};

// a NestedSpanSet over owner's values, owner kept alive by the shared_ptr: an allocation (a
//  std::vector, any allocator) or a handle on memory owned elsewhere
template <typename T, std::size_t depth, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<NestedSpanSet<T, depth, Size_t>> owned_nested_span_set(
    Owner owner, std::shared_ptr<NestedSpanLayout<depth, Size_t> const> layout) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  if (static_cast<std::size_t>(layout->size()) > static_cast<std::size_t>(owner.size()))
    throw std::out_of_range("owned_nested_span_set: the layout exceeds the owner");
  struct Held {
    Owner owner;
    NestedSpanSet<T, depth, Size_t> set;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  held->set = NestedSpanSet<T, depth, Size_t>{held->owner.data(), std::move(layout)};
  return {held, &held->set};  // shares held, points at its set
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_NESTED_HPP_ */
