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
#ifndef MKN_KUL_SPAN_SET_HPP_
#define MKN_KUL_SPAN_SET_HPP_

// SpanSet: a view of spans anywhere in memory. owned_span_set: one block something keeps alive,
//  carved into the set's spans

#include "mkn/kul/span/span.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <memory>
#include <vector>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace mkn::kul {

// spans anywhere in memory, owning none of it
template <typename T, typename Size_t = std::size_t>
class SpanSet {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");

 public:
  using value_type = T;
  using span_type = Span<T, Size_t>;

  SpanSet() = default;
  SpanSet(std::vector<span_type> spans) : m_spans{std::move(spans)} {
    for (auto const& span : m_spans) m_size += span.size();
  }

  void push_back(span_type const span) {  // a copy: one of this set's spans stays valid
    m_spans.push_back(span);
    m_size += span.size();
  }

  span_type operator[](std::size_t i) const { return m_spans[i]; }

  MKN_KUL_FN_SIG_ALL_RET auto begin() const { return m_spans.begin(); }
  MKN_KUL_FN_SIG_ALL_RET auto end() const { return m_spans.end(); }

  // the values of every span
  MKN_KUL_FN_SIG_ALL_RET Size_t const& size() const { return m_size; }
  MKN_KUL_FN_SIG_ALL_RET std::size_t spans() const { return m_spans.size(); }

 private:
  std::vector<span_type> m_spans;
  Size_t m_size = 0;
};

// spans of sizes in turn over owner's values (one block, carved), owner kept alive by the
//  shared_ptr: an allocation (a std::vector, any allocator) or a handle on memory owned elsewhere
template <typename T, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<SpanSet<T, Size_t>> owned_span_set(Owner owner, std::vector<Size_t> const& sizes) {
  static_assert(is_span_like_v<Owner>, "Owner is not Span-able");
  struct Held {
    Owner owner;
    SpanSet<T, Size_t> set;
  };
  auto held = std::make_shared<Held>(Held{std::move(owner), {}});
  auto* at = held->owner.data();
  std::size_t left = held->owner.size();  // counted: no pointer past the owner's end
  for (auto const size : sizes) {
    if (static_cast<std::size_t>(size) > left)
      throw std::out_of_range("owned_span_set: the sizes exceed the owner");
    held->set.push_back(Span<T, Size_t>{at, size});
    at += size;
    left -= static_cast<std::size_t>(size);
  }
  return {held, &held->set};  // shares held, points at its set
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_SET_HPP_ */
