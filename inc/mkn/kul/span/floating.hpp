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
// An empty span takes no slots. FloatingSpanView: the same over plain pointers (device copyable).
//  Its arrays in a memory type (HostMemory by default: its allocator, whether the host accesses
//  it), its steps (zero, reserve, layout) whole in an ops type: the host's where the host accesses
//  the memory, or given: elsewhere (a kernel, a stream) or nothing

#include "mkn/kul/lang/cpp/compiler/def.hpp"
#include "mkn/kul/meta.hpp"

#include <array>
#include <vector>
#include <stdexcept>
#include <limits>
#include <utility>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <concepts>

namespace mkn::kul {

// a arrivals split between head and tail free slots (a <= head + tail): the larger side first,
//  both sides as even after as the room allows
MKN_KUL_FN_SIG_ALL_RET constexpr std::array<std::size_t, 2> split_arrivals(std::size_t const a,
                                                                           std::size_t const head,
                                                                           std::size_t const tail) {
  // the head's share for an even split: ceil((a + head - tail) / 2), none when that is not positive
  std::size_t const even = a + head > tail ? (a + head - tail + 1) / 2 : 0;
  std::size_t const most = a < head ? a : head;
  std::size_t h = even > most ? most : even;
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

// what a FloatingSpanLayout's steps work on: its spans, the arrivals expected per span, whether
//  any are (*expected: none, a reserve has nothing to place), and its block's size (*capacity:
//  layout sets it, when its step is done for one queued on a stream). The steps clear *expected
//  once the arrivals are placed
template <typename SIZE = std::uint32_t>
struct FloatingSpanState {
  FloatingSpanView<SIZE> view;
  SIZE* arrivals = nullptr;
  std::size_t* capacity = nullptr;
  bool* expected = nullptr;
};

// a FloatingSpanLayout's steps, each whole, on the host:
//   zero(p, n)                       n values of a per span array zeroed
//   reserve(state, slides) -> bool   FloatingSpanLayout::reserve
//   layout(state, gaps, moves)       FloatingSpanLayout::layout, the moves appended
// The layout holds its ops (an instance: a stream, a device of its own) and passes on what its
//  steps return: ops queuing them return what to wait on (an event) instead
template <typename SIZE = std::uint32_t>
struct FloatingSpanHostOps {
  // spans a run may slide through to free a slot (each moving one value), before a layout
  static constexpr std::size_t max_slides = 8;

  static void zero(SIZE* const p, std::size_t const n) { std::fill(p, p + n, SIZE{0}); }

  template <typename Moves>
  static bool reserve(FloatingSpanState<SIZE>& state, Moves& slides);

  template <typename Moves>
  static void layout(FloatingSpanState<SIZE>& state, SIZE const* gaps, Moves& moves);

 private:
  // the next non empty span after c slid up one slot into its free slot after it, making that
  //  free first by sliding the span after it (and so on, depth spans): a free slot after c
  template <typename Moves>
  static bool slide_next_(FloatingSpanView<SIZE> const& v, std::size_t const c, Moves& slides,
                          std::size_t const depth) {
    for (std::size_t k = c + 1; k < v.spans; ++k)
      if (v.sizes[k]) {
        auto& start = v.starts[k];
        auto const n = v.sizes[k];
        if (v.next_start(k) == std::size_t{start} + n &&
            (depth == 1 || !slide_next_(v, k, slides, depth - 1)))
          return false;
        slides.push_back({start, static_cast<SIZE>(start + n), 1});
        ++start;
        return true;
      }
    return false;
  }
};

// the memory a FloatingSpanLayout's arrays (and the moves it gives) are in, as a type:
//   allocator<T>   their allocator
//   local          it lives with the host (local memory the host does not access is invalid)
//   accessible     the host dereferences it: the host's steps work on it, and the layout's own
//                   reads (start, size, values, head_room, tail_room) and claims
// Host memory by default. A library defines its others (mkn::gpu: unified memory, faulting or
//  not, device memory) beside its allocators; memory the host does not access has its steps
//  given, and its allocator constructs nothing (a resize does not touch it)
template <typename M>
concept FloatingSpanMemory = requires {
  typename M::template allocator<std::uint32_t>;
  { M::local } -> std::convertible_to<bool>;
  { M::accessible } -> std::convertible_to<bool>;
} && (static_cast<bool>(M::accessible) || !static_cast<bool>(M::local));

struct HostMemory {
  template <typename T>
  using allocator = std::allocator<T>;
  static constexpr bool local = true;
  static constexpr bool accessible = true;
};

// a FloatingSpanLayout's default steps for its memory: the host's where the host accesses it.
//  Otherwise none: each step fails to compile once used, the layout's steps to be given (Ops) or
//  this specialised for its memory
template <typename SIZE, FloatingSpanMemory Memory>
struct floating_span_ops {
  static void zero(SIZE* /*p*/, std::size_t /*n*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its zero");
  }
  template <typename Moves>
  static bool reserve(FloatingSpanState<SIZE>& /*state*/, Moves& /*slides*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its reserve");
    return false;
  }
  template <typename Moves>
  static void layout(FloatingSpanState<SIZE>& /*state*/, SIZE const* /*gaps*/, Moves& /*moves*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its layout");
  }
};

template <typename SIZE, FloatingSpanMemory Memory>
  requires(static_cast<bool>(Memory::accessible))
struct floating_span_ops<SIZE, Memory> : FloatingSpanHostOps<SIZE> {};

// Memory: the memory its arrays are in (HostMemory by default). Ops: its steps (zero, reserve,
//  layout), floating_span_ops for its memory by default, held (given at construction, ops() to
//  change it: a stream). Kernels read the view, claim slots and carry out the moves
template <typename SIZE = std::uint32_t, FloatingSpanMemory Memory = HostMemory,
          typename Ops = floating_span_ops<SIZE, Memory>>
class FloatingSpanLayout {
 public:
  template <typename T>
  using vector_t = std::vector<T, typename Memory::template allocator<T>>;
  using Move = FloatingSpanMove<SIZE>;
  using Moves = vector_t<Move>;
  using View = FloatingSpanView<SIZE>;
  using State = FloatingSpanState<SIZE>;

  FloatingSpanLayout(std::size_t const spans = 0, Ops ops = {}) : ops_{std::move(ops)} {
    resize(spans);
  }

  [[nodiscard]] Ops& ops() { return ops_; }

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
  [[nodiscard]] State state() { return {view(), arrivals_.data(), &capacity_, &expected_}; }

  // spans spans, every one empty, no block (capacity 0), nothing expected. The new arrays made
  //  before any is swapped in: an allocation that throws leaves the layout as it was
  void resize(std::size_t const spans) {
    std::array<vector_t<SIZE>, 5> arrays;
    for (auto& v : arrays) {
      v.resize(spans);
      ops_.zero(v.data(), spans);
    }
    starts_.swap(arrays[0]);
    sizes_.swap(arrays[1]);
    head_.swap(arrays[2]);
    tail_.swap(arrays[3]);
    arrivals_.swap(arrays[4]);
    capacity_ = 0;
    expected_ = false;
  }

  // n more arrivals for span k (throws std::length_error past what SIZE holds)
  void expect(std::size_t const k, std::size_t const n) {
    if (n > std::size_t{(std::numeric_limits<SIZE>::max)()} - arrivals_[k])
      throw std::length_error("FloatingSpanLayout::expect: arrivals past SIZE");
    arrivals_[k] += static_cast<SIZE>(n);
    expected_ = expected_ || n > 0;
  }

  // room for the expected arrivals, each span's split between its head and tail room (the
  //  larger side first), an empty span placed in the room it has (its old place if it still
  //  fits). A span short of room has the spans after it slid along a slot at a time (cascading
  //  through max_slides of them): those moves appended to slides, in the order they are carried
  //  out. Reservations not claimed yet stand (placed again with the new; nothing expected: as they
  //  are, nothing walked). False: some span is
  //  short, the arrivals kept for layout() (the slides made stand: carry them out first). What
  //  the ops' reserve returns: the host's a bool
  decltype(auto) reserve(Moves& slides) {
    auto s = state();
    return ops_.reserve(s, slides);
  }

  // the spans laid out in a new block (capacity() its size after): each after the last, gaps[k]
  //  free slots after it (nullptr: none) plus its expected arrivals and unclaimed reservations,
  //  those its tail room (throws std::length_error, unchanged, if the block passes SIZE). Returns
  //  the moves of the non empty spans from the old block into the new one: appended to moves
  //  (the caller's, what ops queuing the step fill when it runs), else returned
  decltype(auto) layout(Moves& moves, SIZE const* const gaps = nullptr) {
    auto s = state();
    return ops_.layout(s, gaps, moves);
  }
  Moves layout(SIZE const* const gaps = nullptr) {
    Moves moves;
    layout(moves, gaps);
    return moves;
  }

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
  Ops ops_;
  std::size_t capacity_ = 0;
  bool expected_ = false;
  vector_t<SIZE> starts_, sizes_, head_, tail_, arrivals_;
};

template <typename SIZE>
template <typename Moves>
bool FloatingSpanHostOps<SIZE>::reserve(FloatingSpanState<SIZE>& state, Moves& slides) {
  auto const& v = state.view;
  std::size_t const spans = v.spans;
  auto* const starts = v.starts;
  auto* const sizes = v.sizes;
  auto* const arrivals = state.arrivals;
  if (state.expected && !*state.expected) return true;  // nothing to place
  // reservations not claimed yet stand: arrivals again, placed with the new ones
  for (std::size_t c = 0; c < spans; ++c) {
    std::size_t const a = std::size_t{arrivals[c]} + v.head[c] + v.tail[c];
    if (a > std::size_t{(std::numeric_limits<SIZE>::max)()})
      throw std::length_error("FloatingSpanLayout::reserve: arrivals past SIZE");
    arrivals[c] = static_cast<SIZE>(a);
  }
  zero(v.head, spans);
  zero(v.tail, spans);
  auto const short_of_room = [&]() {
    zero(v.head, spans);
    zero(v.tail, spans);
    return false;
  };
  // the first non empty span after c (spans: none), kept as c advances: sizes do not change here,
  //  only starts (slides), read when needed
  std::size_t next = 0;
  auto const next_start = [&](std::size_t const c) -> std::size_t {
    if (next <= c)
      for (next = c + 1; next < spans && sizes[next] == 0;) ++next;
    return next < spans ? std::size_t{starts[next]} : v.capacity;
  };
  std::size_t pos = 0;  // the end of what the spans before have taken
  for (std::size_t c = 0; c < spans; ++c) {
    std::size_t const a = arrivals[c], n = sizes[c];
    if (n == 0 && a == 0) continue;
    if (n > 0) {
      std::size_t const head = starts[c] - pos;
      std::size_t tail = next_start(c) - (std::size_t{starts[c]} + n);
      while (a > head + tail && slide_next_(v, c, slides, max_slides)) ++tail;
      if (a > head + tail) return short_of_room();
      auto const [h, t] = split_arrivals(a, head, tail);
      v.head[c] = static_cast<SIZE>(h);
      v.tail[c] = static_cast<SIZE>(t);
      pos = std::size_t{starts[c]} + n + t;
    } else {
      std::size_t room = next_start(c) - pos;
      while (a > room && slide_next_(v, c, slides, max_slides)) ++room;
      if (a > room) return short_of_room();
      // its old place if it still fits there, else the room's start: not the room's middle, as
      //  a run of empty spans would halve the room at each one
      std::size_t const own = (std::max)(std::size_t{starts[c]}, pos);
      starts[c] = static_cast<SIZE>(own + a <= pos + room ? own : pos);
      v.tail[c] = static_cast<SIZE>(a);
      pos = std::size_t{starts[c]} + a;
    }
  }
  zero(arrivals, spans);
  if (state.expected) *state.expected = false;
  return true;
}

template <typename SIZE>
template <typename Moves>
void FloatingSpanHostOps<SIZE>::layout(FloatingSpanState<SIZE>& state, SIZE const* const gaps,
                                       Moves& moves) {
  auto& v = state.view;
  auto* const arrivals = state.arrivals;
  // each span's room: its expected arrivals and its reservations not claimed yet
  auto const room = [&](std::size_t const k) {
    return std::size_t{arrivals[k]} + v.head[k] + v.tail[k];
  };
  // checked before anything changes: every place within what SIZE holds (throws
  //  std::length_error), the moves' memory taken (one per span at most): a failure leaves the
  //  layout as it was
  std::size_t end = 0;
  for (std::size_t k = 0; k < v.spans; ++k) {
    end += v.sizes[k] + room(k) + (gaps ? std::size_t{gaps[k]} : 0);
    if (end > std::size_t{(std::numeric_limits<SIZE>::max)()})
      throw std::length_error("FloatingSpanLayout::layout: the block past SIZE");
  }
  moves.reserve(moves.size() + v.spans);
  std::size_t pos = 0;
  for (std::size_t k = 0; k < v.spans; ++k) {
    std::size_t const n = v.sizes[k], r = room(k);
    if (n > 0) moves.push_back({v.starts[k], static_cast<SIZE>(pos), static_cast<SIZE>(n)});
    v.starts[k] = static_cast<SIZE>(pos);
    v.head[k] = 0;
    v.tail[k] = static_cast<SIZE>(r);
    pos += n + r + (gaps ? std::size_t{gaps[k]} : 0);
    arrivals[k] = 0;
  }
  v.capacity = pos;
  *state.capacity = pos;
  if (state.expected) *state.expected = false;
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_FLOATING_HPP_ */
