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
#ifndef MKN_KUL_SPAN_FLOATING_HPP_
#define MKN_KUL_SPAN_FLOATING_HPP_

// FloatingSpanLayout: spans in one block of slots, in order, each with free slots around it that
//  it grows into (arrivals) without moving the others; when one runs out of room the spans are
//  laid out again. The layout alone, no memory: it says where values go, as moves the owner of
//  the values carries out (its columns, on its device), never touching them itself.
//   expect(k, n) then reserve()    room for n arrivals in span k: split between the free slots
//                                  before and after it (its head and tail room), a neighbour slid
//                                  one slot along (a move) to make room, else false: lay out
//   claim(k), take(k, n)           arrival slots, one at a time or n together
//   layout(gaps)                   each span moved into a new block, gaps[k] free slots after it
//                                  plus its expected arrivals (as its tail room)
// An empty span takes no slots. FloatingSpanView: the same over plain pointers (device copyable)

#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace mkn::kul {

// a arrivals split between head and tail free slots (a <= head + tail): the larger side first,
//  both sides as even after as the room allows
MKN_KUL_FN_SIG_ALL_RET constexpr std::array<std::size_t, 2> split_arrivals(std::size_t const a,
                                                                           std::size_t const head,
                                                                           std::size_t const tail) {
  long const even =
      (static_cast<long>(a) + static_cast<long>(head) - static_cast<long>(tail) + 1) / 2;
  long const most = static_cast<long>(a < head ? a : head);
  std::size_t h = static_cast<std::size_t>(even < 0 ? 0 : (even > most ? most : even));
  std::size_t t = a - h;
  if (t > tail) {
    t = tail;
    h = a - t;
  }
  return {h, t};
}

// count values from slot from to slot to: within a block (a slide), or from the old block into
//  the new one (a layout)
template <typename SIZE = std::uint32_t>
struct FloatingSpanMove {
  SIZE from, to, count;
  bool operator==(FloatingSpanMove const&) const = default;
};

// arrival slots taken together: head_n before the span at head_at, tail_n after it at tail_at
template <typename SIZE = std::uint32_t>
struct FloatingSpanTaken {
  SIZE head_at, head_n, tail_at, tail_n;
};

// a FloatingSpanLayout's spans over plain pointers (device copyable): read, claimed
template <typename SIZE = std::uint32_t>
struct FloatingSpanView {
  std::size_t spans = 0, capacity = 0;
  SIZE* starts = nullptr;
  SIZE* sizes = nullptr;
  SIZE* head = nullptr;  // reserved slots before each span, after it
  SIZE* tail = nullptr;

  MKN_KUL_FN_SIG_ALL_RET constexpr std::size_t start(std::size_t const k) const {
    return starts[k];
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr std::size_t size(std::size_t const k) const { return sizes[k]; }
  // the end of the last non empty span before k (0: none), the start of the first after it
  //  (capacity: none)
  MKN_KUL_FN_SIG_ALL_RET constexpr std::size_t prev_end(std::size_t const k) const {
    for (std::size_t j = k; j-- > 0;)
      if (sizes[j]) return std::size_t{starts[j]} + sizes[j];
    return 0;
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr std::size_t next_start(std::size_t const k) const {
    for (std::size_t j = k + 1; j < spans; ++j)
      if (sizes[j]) return starts[j];
    return capacity;
  }
  MKN_KUL_FN_SIG_ALL_RET constexpr bool reserved(std::size_t const k) const {
    return head[k] + tail[k] > 0;
  }
  // a reserved slot of span k, now its: the head's while it has any, else the tail's
  MKN_KUL_FN_SIG_ALL_RET constexpr std::size_t claim(std::size_t const k) const {
    ++sizes[k];
    if (head[k] > 0) {
      --head[k];
      return --starts[k];
    }
    --tail[k];
    return std::size_t{starts[k]} + sizes[k] - 1;
  }
  // n reserved slots of span k, now its: the head's first, then the tail's
  MKN_KUL_FN_SIG_ALL_RET constexpr FloatingSpanTaken<SIZE> take(std::size_t const k,
                                                                std::size_t const n) const {
    auto const h = static_cast<SIZE>(n < head[k] ? n : head[k]);
    auto const t = static_cast<SIZE>(n - h);
    starts[k] -= h;
    head[k] -= h;
    FloatingSpanTaken<SIZE> const taken{starts[k], h, static_cast<SIZE>(starts[k] + sizes[k] + h),
                                        t};
    tail[k] -= t;
    sizes[k] += static_cast<SIZE>(n);
    return taken;
  }
};

// Alloc: the allocator of the per span arrays (the view's pointers) and of the moves it returns,
//  eg managed memory (mkn::gpu::ManagedAllocator): the host lays out, kernels read the view,
//  claim slots and carry out the moves
template <typename SIZE = std::uint32_t, template <typename> typename Alloc = std::allocator>
class FloatingSpanLayout {
 public:
  template <typename T>
  using vector_t = std::vector<T, Alloc<T>>;
  using Move = FloatingSpanMove<SIZE>;
  using Moves = vector_t<Move>;
  using View = FloatingSpanView<SIZE>;
  // spans a run may slide through to free a slot (each moving one value), before a layout
  static constexpr std::size_t max_slides = 8;

  FloatingSpanLayout(std::size_t const spans = 0) { resize_(spans); }

  [[nodiscard]] std::size_t spans() const { return sizes_.size(); }
  [[nodiscard]] std::size_t capacity() const { return capacity_; }
  [[nodiscard]] std::size_t start(std::size_t const k) const { return starts_[k]; }
  [[nodiscard]] std::size_t size(std::size_t const k) const { return sizes_[k]; }
  [[nodiscard]] std::size_t values() const {
    std::size_t n = 0;
    for (std::size_t k = 0; k < spans(); ++k) n += sizes_[k];
    return n;
  }
  [[nodiscard]] View view() {
    return {spans(), capacity_, starts_.data(), sizes_.data(), head_.data(), tail_.data()};
  }

  void expect(std::size_t const k, std::size_t const n) { arrivals_[k] += static_cast<SIZE>(n); }

  // room for the expected arrivals, each span's split between its head and tail room (the
  //  larger side first), an empty span placed in the room it has (its old place if it still
  //  fits). A span short of room has the spans after it slid along a slot at a time (cascading
  //  through max_slides of them): those moves appended to slides, in the order they are carried
  //  out. False: some span is short, the arrivals kept for layout() (the slides made stand: carry
  //  them out first)
  bool reserve(Moves& slides);

  // the spans laid out in a new block (capacity() its size after): each after the last, gaps[k]
  //  free slots after it (nullptr: none) plus its expected arrivals, those its tail room. Returns
  //  the moves of the non empty spans from the old block into the new one
  Moves layout(SIZE const* gaps = nullptr);

  // span k emptied (its slots free)
  void clear(std::size_t const k) { sizes_[k] = 0; }
  // span k's reserved slots taken, one at a time (claim) or n together (take)
  std::size_t claim(std::size_t const k) { return view().claim(k); }
  FloatingSpanTaken<SIZE> take(std::size_t const k, std::size_t const n) {
    return view().take(k, n);
  }
  [[nodiscard]] std::size_t head_room(std::size_t const k) const { return head_[k]; }
  [[nodiscard]] std::size_t tail_room(std::size_t const k) const { return tail_[k]; }

 private:
  void resize_(std::size_t const spans) {
    for (auto* v : {&starts_, &sizes_, &head_, &tail_, &arrivals_}) {
      v->resize(spans);
      std::fill(v->data(), v->data() + spans, SIZE{0});
    }
  }
  // the next non empty span after c slid up one slot into its free slot after it, making that
  //  free first by sliding the span after it (and so on, depth spans): a free slot after c
  bool slide_next_(std::size_t const c, Moves& slides, std::size_t const depth) {
    auto const v = view();
    for (std::size_t k = c + 1; k < spans(); ++k)
      if (sizes_[k]) {
        auto& start = starts_[k];
        auto const n = sizes_[k];
        if (v.next_start(k) == std::size_t{start} + n &&
            (depth == 1 || !slide_next_(k, slides, depth - 1)))
          return false;
        slides.push_back({start, static_cast<SIZE>(start + n), 1});
        ++start;
        return true;
      }
    return false;
  }

  std::size_t capacity_ = 0;
  vector_t<SIZE> starts_, sizes_, head_, tail_, arrivals_;
};

template <typename SIZE, template <typename> typename Alloc>
bool FloatingSpanLayout<SIZE, Alloc>::reserve(Moves& slides) {
  auto* const arrivals = arrivals_.data();
  std::fill(head_.data(), head_.data() + spans(), SIZE{0});
  std::fill(tail_.data(), tail_.data() + spans(), SIZE{0});
  auto const v = view();
  std::size_t pos = 0;  // the end of what the spans before have taken
  for (std::size_t c = 0; c < spans(); ++c) {
    std::size_t const a = arrivals[c], n = sizes_[c];
    if (n == 0 && a == 0) continue;
    if (n > 0) {
      std::size_t const head = starts_[c] - pos;
      std::size_t tail = v.next_start(c) - (std::size_t{starts_[c]} + n);
      while (a > head + tail && slide_next_(c, slides, max_slides)) ++tail;
      if (a > head + tail) {
        std::fill(head_.data(), head_.data() + spans(), SIZE{0});
        std::fill(tail_.data(), tail_.data() + spans(), SIZE{0});
        return false;
      }
      auto const [h, t] = split_arrivals(a, head, tail);
      head_[c] = static_cast<SIZE>(h);
      tail_[c] = static_cast<SIZE>(t);
      pos = std::size_t{starts_[c]} + n + t;
    } else {
      std::size_t room = v.next_start(c) - pos;
      while (a > room && slide_next_(c, slides, max_slides)) ++room;
      if (a > room) {
        std::fill(head_.data(), head_.data() + spans(), SIZE{0});
        std::fill(tail_.data(), tail_.data() + spans(), SIZE{0});
        return false;
      }
      // its old place if it still fits there, else the room's start: not the room's middle, as
      //  a run of empty spans would halve the room at each one
      std::size_t const own = (std::max)(std::size_t{starts_[c]}, pos);
      starts_[c] = static_cast<SIZE>(own + a <= pos + room ? own : pos);
      tail_[c] = static_cast<SIZE>(a);
      pos = std::size_t{starts_[c]} + a;
    }
  }
  std::fill(arrivals, arrivals + spans(), SIZE{0});
  return true;
}

template <typename SIZE, template <typename> typename Alloc>
auto FloatingSpanLayout<SIZE, Alloc>::layout(SIZE const* const gaps) -> Moves {
  Moves moves;
  std::size_t pos = 0;
  for (std::size_t k = 0; k < spans(); ++k) {
    std::size_t const n = sizes_[k];
    if (n > 0) moves.push_back({starts_[k], static_cast<SIZE>(pos), static_cast<SIZE>(n)});
    starts_[k] = static_cast<SIZE>(pos);
    head_[k] = 0;
    tail_[k] = arrivals_[k];
    pos += n + arrivals_[k] + (gaps ? std::size_t{gaps[k]} : 0);
    arrivals_[k] = 0;
  }
  capacity_ = pos;
  return moves;
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_FLOATING_HPP_ */
