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
//   insert(k, slides), remove(k, i) one value in or out of span k, outside a reserve
//   adopt(capacity)                a block its owner laid out: the view as written (a kernel's)
//   layout(gaps)                   each span moved into a new block, gaps[k] free slots after it
//                                  plus its expected arrivals (as its tail room)
// Placed packed (as above) or in regions: a layout gives each span a region (its values, its
//  gaps, its arrivals) and centres it there, a reserve splits its arrivals within its region and
//  never slides a neighbour (each span's reserve its own: a thread a span on a device). An empty
//  span takes no slots (packed).
//   spread_by_weight(...)          gaps: free slots spread over the spans by weight
//   carry_out                      the moves over a column: slides within it, a layout's into a new
//                                  one FloatingSpanView: the same over plain pointers (device
//                                  copyable).
//  Its arrays in a memory type (HostMemory by default: its allocator, whether the host accesses
//  it), its steps (zero, reserve, layout) whole in an ops type: the host's where the host accesses
//  the memory, or given: elsewhere (a kernel, a stream) or nothing

#include "mkn/kul/lang/cpp/compiler/def.hpp"
#include "mkn/kul/int.hpp"
#include "mkn/kul/meta.hpp"
#include "mkn/kul/dao/fn.hpp"
#include "mkn/kul/limits.hpp"

#include <array>
#include <vector>
#include <stdexcept>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <concepts>
#include <span>
#include <ranges>
#include <iterator>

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
template <typename Size_t = std::uint32_t>
struct FloatingSpanMove {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  Size_t from, to, count;
  bool operator==(FloatingSpanMove const&) const = default;
};

// arrival slots taken together: head_n before the span at head_at, tail_n after it at tail_at
template <typename Size_t = std::uint32_t>
struct FloatingSpanTaken {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  Size_t head_at, head_n, tail_at, tail_n;
};

// a FloatingSpanLayout's spans over plain pointers (device copyable): read, claimed
template <typename Size_t = std::uint32_t>
struct FloatingSpanView {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  std::size_t spans = 0, capacity = 0;
  Size_t* starts = nullptr;
  Size_t* sizes = nullptr;
  Size_t* head = nullptr;  // reserved slots before each span, after it
  Size_t* tail = nullptr;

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
  MKN_KUL_FN_SIG_ALL_RET constexpr FloatingSpanTaken<Size_t> take(std::size_t const k,
                                                                  std::size_t const n) const {
    auto const h = static_cast<Size_t>(n < head[k] ? n : head[k]);
    auto const t = static_cast<Size_t>(n - h);
    starts[k] -= h;
    head[k] -= h;
    FloatingSpanTaken<Size_t> const taken{starts[k], h,
                                          static_cast<Size_t>(starts[k] + sizes[k] + h), t};
    tail[k] -= t;
    sizes[k] += static_cast<Size_t>(n);
    return taken;
  }
};

// how a FloatingSpanLayout places its spans: packed (each after the last, arrivals in its tail
//  room, neighbours slid for more) or in regions (each centred in its own region, arrivals split
//  within it, no slides)
enum class FloatingSpanPlacement : std::uint8_t { packed, regions };

// what a FloatingSpanLayout's steps work on: its spans, the arrivals expected per span, whether
//  any are (*expected: none, a reserve has nothing to place), and its block's size (*capacity:
//  layout sets it, when its step is done for one queued on a stream). The steps clear *expected
//  once the arrivals are placed. Placed in regions: regions[k] where span k's region starts
//  (regions[spans] the block's end), a layout's (*regions_laid: none before one)
template <typename Size_t = std::uint32_t>
struct FloatingSpanState {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  FloatingSpanView<Size_t> view;
  Size_t* arrivals = nullptr;
  std::size_t* capacity = nullptr;
  bool* expected = nullptr;
  FloatingSpanPlacement placement = FloatingSpanPlacement::packed;
  Size_t* regions = nullptr;
  bool* regions_laid = nullptr;
};

// total free slots spread over spans by weight (weights[k] span k's, none negative): span k's gap
//  the running total of the shares up to it rounded, less that before it (a span whose share is
//  under 1 gets one now and then, not never); no weight, no gaps. gaps as many as weights. Also
//  spread_by_weight(total, weights, gaps), the parameter set made from them
template <typename Size_t = std::uint32_t>
struct WeightedSpread {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  std::size_t total = 0;
  std::span<double const> weights;
  std::span<Size_t> gaps;
};
template <typename Weights, typename Gaps>
WeightedSpread(std::size_t, Weights&&, Gaps&&)
    -> WeightedSpread<std::ranges::range_value_t<std::remove_cvref_t<Gaps>>>;

template <typename Size_t>
void spread_by_weight(WeightedSpread<Size_t> const& spread) {
  auto const& [total, weights, gaps] = spread;
  // the weights scaled by the largest (each at most 1, their sum at most their count): no
  //  overflow in a sum or a share however large they are
  double top = 0;
  for (auto const w : weights) top = w > top ? w : top;
  double sum = 0;
  if (top > 0)
    for (auto const w : weights) sum += w / top;
  double running = 0;
  std::size_t given = 0;
  for (std::size_t k = 0; k < gaps.size(); ++k) {
    if (sum > 0) running += static_cast<double>(total) * (weights[k] / top / sum);
    auto const upto = static_cast<std::size_t>(std::llround(running));
    gaps[k] = static_cast<Size_t>(upto - given);
    given = upto;
  }
}
MKN_KUL_DAO_FN(void, spread_by_weight, WeightedSpread)

// moves carried out over a column (its values contiguous: std::data): slides within it, in order
//  (a slide's source and destination may overlap)
template <typename Moves, typename Column>
void carry_out(Moves const& moves, Column& column) {
  auto* const p = std::data(column);
  for (auto const& m : moves)
    if (m.to < m.from)
      std::copy(p + m.from, p + m.from + m.count, p + m.to);
    else if (m.from < m.to)
      std::copy_backward(p + m.from, p + m.from + m.count, p + m.to + m.count);
}
// a layout's moves from the old block's column into the new block's (sized for it)
template <typename Moves, typename From, typename To>
void carry_out(Moves const& moves, From const& from, To& to) {
  auto const* const src = std::data(from);
  auto* const dst = std::data(to);
  for (auto const& m : moves) std::copy(src + m.from, src + m.from + m.count, dst + m.to);
}

// a FloatingSpanLayout's steps, each whole, on the host:
//   zero(p, n)                       n values of a per span array zeroed
//   reserve(state, slides) -> bool   FloatingSpanLayout::reserve
//   layout(state, gaps, moves)       FloatingSpanLayout::layout, the moves appended
// The layout holds its ops (an instance: a stream, a device of its own) and passes on what its
//  steps return: ops queuing them return what to wait on (an event) instead
template <typename Size_t = std::uint32_t>
struct FloatingSpanHostOps {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  // spans a run may slide through to free a slot (each moving one value), before a layout
  static constexpr std::size_t max_slides = 8;

  static void zero(Size_t* const p, std::size_t const n) { std::fill(p, p + n, Size_t{0}); }

  template <typename Moves>
  static bool reserve(FloatingSpanState<Size_t>& state, Moves& slides);

  template <typename Moves>
  static void layout(FloatingSpanState<Size_t>& state, Size_t const* gaps, Moves& moves);

 private:
  template <typename Moves>
  static bool reserve_packed_(FloatingSpanState<Size_t>& state, Moves& slides);
  static bool reserve_in_regions_(FloatingSpanState<Size_t>& state);
  // reservations not claimed yet: arrivals again, placed with the new ones (throws past Size_t,
  //  every span checked before any changes: a throw leaves them as they were)
  static void fold_reservations_(FloatingSpanState<Size_t>& state) {
    auto const& v = state.view;
    // span c's arrivals and unclaimed reservations into sum, false past Size_t (summed in Size_t:
    //  past it is an overflow, whatever its width)
    auto const fold = [&](std::size_t const c, Size_t& sum) {
      return !add_overflows(state.arrivals[c], v.head[c], sum) &&
             !add_overflows(sum, v.tail[c], sum);
    };
    Size_t sum = 0;
    for (std::size_t c = 0; c < v.spans; ++c)
      if (!fold(c, sum))
        throw std::length_error("FloatingSpanLayout::reserve: arrivals past Size_t");
    for (std::size_t c = 0; c < v.spans; ++c) {
      fold(c, sum);
      state.arrivals[c] = sum;
    }
    zero(v.head, v.spans);
    zero(v.tail, v.spans);
  }
};

namespace detail {
// packed: span k's slots (its values and its reserved head and tail), whether it has any, and the
//  end of the last span before k having any (0: none), the start of the first after it (capacity)
template <typename Size_t>
constexpr std::size_t floating_from(FloatingSpanView<Size_t> const& v, std::size_t const k) {
  return std::size_t{v.starts[k]} - v.head[k];
}
template <typename Size_t>
constexpr std::size_t floating_to(FloatingSpanView<Size_t> const& v, std::size_t const k) {
  return std::size_t{v.starts[k]} + v.sizes[k] + v.tail[k];
}
template <typename Size_t>
constexpr bool floating_held(FloatingSpanView<Size_t> const& v, std::size_t const k) {
  return v.sizes[k] + v.head[k] + v.tail[k] > 0;
}
template <typename Size_t>
constexpr std::size_t floating_lower(FloatingSpanView<Size_t> const& v, std::size_t const k) {
  for (std::size_t j = k; j-- > 0;)
    if (floating_held(v, j)) return floating_to(v, j);
  return 0;
}
template <typename Size_t>
constexpr std::size_t floating_upper(FloatingSpanView<Size_t> const& v, std::size_t const k) {
  for (std::size_t j = k + 1; j < v.spans; ++j)
    if (floating_held(v, j)) return floating_from(v, j);
  return v.capacity;
}

// the next span after c holding slots slid up one into the free slot after it, the span after
//  it slid first to make that free (and so on, max_slides spans): a free slot after c. A span's
//  values move (its first to after its last: a slide appended, the furthest span's first), its
//  reservations with it
template <typename Size_t, typename Moves>
bool floating_slide_next(FloatingSpanView<Size_t> const& v, std::size_t const c, Moves& slides) {
  std::array<std::size_t, FloatingSpanHostOps<Size_t>::max_slides> chain;
  std::size_t n = 0;
  for (std::size_t k = c + 1; k < v.spans && n < chain.size(); ++k) {
    if (!floating_held(v, k)) continue;
    chain[n++] = k;
    if (floating_upper(v, k) == floating_to(v, k)) continue;  // no room: the next slides first
    while (n-- > 0) {
      auto& start = v.starts[chain[n]];
      if (auto const size = v.sizes[chain[n]])
        slides.push_back({start, static_cast<Size_t>(start + size), 1});
      ++start;
    }
    return true;
  }
  return false;
}
// the previous span before c holding slots slid down one the same way (its last value to before
//  its first): a free slot before c
template <typename Size_t, typename Moves>
bool floating_slide_prev(FloatingSpanView<Size_t> const& v, std::size_t const c, Moves& slides) {
  std::array<std::size_t, FloatingSpanHostOps<Size_t>::max_slides> chain;
  std::size_t n = 0;
  for (std::size_t k = c; k-- > 0 && n < chain.size();) {
    if (!floating_held(v, k)) continue;
    chain[n++] = k;
    if (floating_lower(v, k) == floating_from(v, k)) continue;
    while (n-- > 0) {
      auto& start = v.starts[chain[n]];
      if (auto const size = v.sizes[chain[n]])
        slides.push_back(
            {static_cast<Size_t>(start + size - 1), static_cast<Size_t>(start - 1), 1});
      --start;
    }
    return true;
  }
  return false;
}
}  // namespace detail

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
template <typename Size_t, FloatingSpanMemory Memory>
struct floating_span_ops {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");
  static void zero(Size_t* /*p*/, std::size_t /*n*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its zero");
  }
  template <typename Moves>
  static bool reserve(FloatingSpanState<Size_t>& /*state*/, Moves& /*slides*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its reserve");
    return false;
  }
  template <typename Moves>
  static void layout(FloatingSpanState<Size_t>& /*state*/, Size_t const* /*gaps*/,
                     Moves& /*moves*/) {
    static_assert(dependent_false_v<Memory>, "memory the host does not access: give its layout");
  }
};

template <typename Size_t, FloatingSpanMemory Memory>
  requires(static_cast<bool>(Memory::accessible))
struct floating_span_ops<Size_t, Memory> : FloatingSpanHostOps<Size_t> {};

// Memory: the memory its arrays are in (HostMemory by default). Ops: its steps (zero, reserve,
//  layout), floating_span_ops for its memory by default, held (given at construction, ops() to
//  change it: a stream). Kernels read the view, claim slots and carry out the moves
// ops whose layout step is done when it returns (void: not queued), the moves filled
template <typename Ops, typename Size_t, typename Moves>
concept floating_span_layout_returns_moves = std::is_void_v<decltype(std::declval<Ops&>().layout(
    std::declval<FloatingSpanState<Size_t>&>(), std::declval<Size_t const*>(),
    std::declval<Moves&>()))>;

template <typename Size_t = std::uint32_t, FloatingSpanMemory Memory = HostMemory,
          typename Ops = floating_span_ops<Size_t, Memory>>
class FloatingSpanLayout {
  static_assert(std::is_unsigned_v<Size_t>, "Size_t: an unsigned integer");

 public:
  template <typename T>
  using vector_t = std::vector<T, typename Memory::template allocator<T>>;
  using Move = FloatingSpanMove<Size_t>;
  using Moves = vector_t<Move>;
  using View = FloatingSpanView<Size_t>;
  using State = FloatingSpanState<Size_t>;

  using Placement = FloatingSpanPlacement;

  FloatingSpanLayout(std::size_t const spans = 0, Ops ops = {},
                     Placement const placement = Placement::packed)
      : ops_{std::move(ops)}, placement_{placement} {
    resize(spans);
  }

  [[nodiscard]] Ops& ops() { return ops_; }

  [[nodiscard]] std::size_t spans() const { return sizes_.size(); }
  [[nodiscard]] std::size_t capacity() const { return capacity_; }
  [[nodiscard]] std::size_t start(std::size_t const k) const { return starts_[k]; }
  [[nodiscard]] std::size_t size(std::size_t const k) const { return sizes_[k]; }
  // every span's start, size: read only (a copy of the view for readers of a const layout)
  [[nodiscard]] Size_t const* starts() const { return starts_.data(); }
  [[nodiscard]] Size_t const* sizes() const { return sizes_.data(); }
  [[nodiscard]] std::size_t values() const {
    std::size_t n = 0;
    for (std::size_t k = 0; k < spans(); ++k) n += sizes_[k];
    return n;
  }
  [[nodiscard]] View view() {
    return {spans(), capacity_, starts_.data(), sizes_.data(), head_.data(), tail_.data()};
  }
  [[nodiscard]] State state() {
    return {view(),     arrivals_.data(), &capacity_,    &expected_,
            placement_, regions_.data(),  &regions_laid_};
  }
  [[nodiscard]] Placement placement() const { return placement_; }
  // where span k's region starts (k == spans(): the block's end), placed in regions after a layout
  [[nodiscard]] std::size_t region(std::size_t const k) const { return regions_[k]; }
  [[nodiscard]] bool regions_laid() const { return regions_laid_; }

  // spans spans, every one empty, no block (capacity 0), nothing expected. As many as it has:
  //  its arrays zeroed in place (nothing allocated); else new arrays made before any is swapped
  //  in: an allocation that throws leaves the layout as it was
  void resize(std::size_t const spans) {
    if (spans == this->spans() &&
        regions_.size() == (placement_ == Placement::regions ? spans + 1 : 0)) {
      for (auto* const a : {&starts_, &sizes_, &head_, &tail_, &arrivals_, &regions_})
        ops_.zero(a->data(), a->size());
      capacity_ = 0;
      expected_ = regions_laid_ = false;
      return;
    }
    std::array<vector_t<Size_t>, 6> arrays;
    for (std::size_t i = 0; i < arrays.size(); ++i) {
      auto const n = i == 5 ? (placement_ == Placement::regions ? spans + 1 : 0) : spans;
      arrays[i].resize(n);
      ops_.zero(arrays[i].data(), n);
    }
    starts_.swap(arrays[0]);
    sizes_.swap(arrays[1]);
    head_.swap(arrays[2]);
    tail_.swap(arrays[3]);
    arrivals_.swap(arrays[4]);
    regions_.swap(arrays[5]);
    capacity_ = 0;
    expected_ = regions_laid_ = false;
  }

  // n more arrivals for span k (throws std::length_error past what Size_t holds)
  void expect(std::size_t const k, std::size_t const n) {
    if (n > std::size_t{max_v<Size_t>} - arrivals_[k])
      throw std::length_error("FloatingSpanLayout::expect: arrivals past Size_t");
    arrivals_[k] += static_cast<Size_t>(n);
    expected_ = expected_ || n > 0;
  }

  // room for the expected arrivals, each span's split between its head and tail room (the
  //  larger side first). Packed: an empty span placed in the room it has (its old place if it
  //  still fits); a span short of room has the spans after it slid along a slot at a time
  //  (cascading through max_slides of them): those moves appended to slides, in the order they
  //  are carried out. In regions: within each span's region, nothing slid (no regions laid yet:
  //  short). Reservations not claimed yet stand (placed again with the new; nothing expected: as
  //  they are, nothing walked). False: some span is short, the arrivals kept for layout() (the
  //  slides made stand: carry them out first). What the ops' reserve returns: the host's a bool
  decltype(auto) reserve(Moves& slides) {
    auto s = state();
    return ops_.reserve(s, slides);
  }

  // the spans laid out in a new block (capacity() its size after): each after the last, gaps[k]
  //  free slots after it (nullptr: none) plus its expected arrivals and unclaimed reservations,
  //  those its tail room (throws std::length_error, unchanged, if the block passes Size_t). In
  //  regions: each span's region all of those, the span centred in it, its arrivals then reserved
  //  in it (reserve). Returns
  //  the moves of the non empty spans from the old block into the new one: appended to moves
  //  (the caller's, what ops queuing the step fill when it runs), else returned
  decltype(auto) layout(Moves& moves, Size_t const* const gaps = nullptr) {
    auto s = state();
    return ops_.layout(s, gaps, moves);
  }
  // ops returning the moves at once only: a queued step would fill this local after it is gone
  Moves layout(Size_t const* const gaps = nullptr)
    requires floating_span_layout_returns_moves<Ops, Size_t, Moves>
  {
    Moves moves;
    layout(moves, gaps);
    return moves;
  }

  // span k emptied (its slots free)
  void clear(std::size_t const k) { sizes_[k] = 0; }

  // a block of capacity slots laid out by the layout's owner (values already in place, nothing
  //  moved): the view as written (each span's start, size, head and tail room: in order, within
  //  capacity, none reserved where zero), nothing expected; placed in regions, none laid (the next
  //  reserve is short: layout() lays them). Throws std::length_error past what Size_t holds,
  //  unchanged
  void adopt(std::size_t const capacity) {
    if (capacity > std::size_t{max_v<Size_t>})
      throw std::length_error("FloatingSpanLayout::adopt: the block past Size_t");
    ops_.zero(arrivals_.data(), spans());
    capacity_ = capacity;
    expected_ = regions_laid_ = false;
  }
  // span k's reserved slots taken, one at a time (claim) or n together (take)
  std::size_t claim(std::size_t const k) { return view().claim(k); }
  FloatingSpanTaken<Size_t> take(std::size_t const k, std::size_t const n) {
    return view().take(k, n);
  }
  [[nodiscard]] std::size_t head_room(std::size_t const k) const { return head_[k]; }
  [[nodiscard]] std::size_t tail_room(std::size_t const k) const { return tail_[k]; }

  // one value into span k now, outside a reserve: a free slot (not a reservation) next to it, on
  //  the side with more room; an empty span holding no slots takes its old place if free, else
  //  the middle of the room it is in. Packed: with no room, the span after it slid along, else
  //  the one before (cascading as reserve's: moves appended to slides, carried out first; each
  //  move's from is free after). In regions: within its region, nothing slid. Reservations stand
  //  (a span's move with it). The slot, or none: no room. On the host, over local memory (nothing
  //  faulted over: a layout in other memory places values by reserve and claims, in kernels)
  template <typename Moves>
  std::optional<std::size_t> insert(std::size_t const k, Moves& slides)
    requires(static_cast<bool>(Memory::local))
  {
    auto const v = view();
    auto [lower, upper] = room_(k);
    bool const packed = placement_ == Placement::packed;
    auto const slide = [&](std::size_t& head, std::size_t& tail) {
      if (!packed) return;
      if (detail::floating_slide_next(v, k, slides))
        ++tail;
      else if (detail::floating_slide_prev(v, k, slides))
        ++head;
    };
    if (!detail::floating_held(v, k)) {
      std::size_t head = 0, tail = 0;
      if (lower == upper) slide(head, tail);
      lower -= head;
      upper += tail;
      if (lower == upper) return std::nullopt;
      if (starts_[k] < lower || starts_[k] >= upper)
        starts_[k] = static_cast<Size_t>(lower + (upper - lower) / 2);
      sizes_[k] = 1;
      return starts_[k];
    }
    std::size_t head = detail::floating_from(v, k) - lower;
    std::size_t tail = upper - detail::floating_to(v, k);
    if (head == 0 && tail == 0) slide(head, tail);
    if (head == 0 && tail == 0) return std::nullopt;
    if (tail >= head) return std::size_t{starts_[k]} + sizes_[k]++;
    ++sizes_[k];
    return --starts_[k];
  }

  // value i of span k (start(k) <= i < start(k) + size(k)) out of it: its last value moved into
  //  slot i when its room after is no more than before (the span shrinks at its end), else its
  //  first (it shrinks at its start); reservations stand. The move (count 0: i was the one
  //  moved, nothing to move), its from no longer the span's value. On the host, as insert
  Move remove(std::size_t const k, std::size_t const i)
    requires(static_cast<bool>(Memory::local))
  {
    auto const v = view();
    auto const [lower, upper] = room_(k);
    std::size_t const head = detail::floating_from(v, k) - lower;
    std::size_t const tail = upper - detail::floating_to(v, k);
    Size_t from = starts_[k];
    if (tail <= head)
      from = static_cast<Size_t>(from + sizes_[k] - 1);
    else
      ++starts_[k];
    --sizes_[k];
    return {from, static_cast<Size_t>(i), static_cast<Size_t>(from != i)};
  }

 private:
  // the room span k is in: its region once laid, else (packed, or regions not laid: adopted,
  //  resized) from the spans holding slots before it to those after
  std::array<std::size_t, 2> room_(std::size_t const k) {
    if (placement_ == Placement::regions && regions_laid_) return {regions_[k], regions_[k + 1]};
    auto const v = view();
    return {detail::floating_lower(v, k), detail::floating_upper(v, k)};
  }

  Ops ops_;
  Placement placement_ = Placement::packed;
  std::size_t capacity_ = 0;
  bool expected_ = false, regions_laid_ = false;
  vector_t<Size_t> starts_, sizes_, head_, tail_, arrivals_, regions_;
};

template <typename Size_t>
template <typename Moves>
bool FloatingSpanHostOps<Size_t>::reserve(FloatingSpanState<Size_t>& state, Moves& slides) {
  if (state.expected && !*state.expected) return true;  // nothing to place
  if (state.placement == FloatingSpanPlacement::regions) return reserve_in_regions_(state);
  return reserve_packed_(state, slides);
}

template <typename Size_t>
bool FloatingSpanHostOps<Size_t>::reserve_in_regions_(FloatingSpanState<Size_t>& state) {
  auto const& v = state.view;
  auto const* const regions = state.regions;
  auto* const arrivals = state.arrivals;
  if (!state.regions_laid || !*state.regions_laid) return false;
  fold_reservations_(state);
  // the free slots before span c in its region, after it
  auto const free = [&](std::size_t const c) {
    std::size_t const start = v.starts[c], end = start + v.sizes[c];
    return std::array<std::size_t, 2>{start - regions[c], std::size_t{regions[c + 1]} - end};
  };
  for (std::size_t c = 0; c < v.spans; ++c) {  // checked first: short, nothing reserved
    auto const [head, tail] = free(c);
    if (arrivals[c] > head + tail) return false;
  }
  for (std::size_t c = 0; c < v.spans; ++c) {
    auto const [head, tail] = free(c);
    auto const [h, t] = split_arrivals(arrivals[c], head, tail);
    v.head[c] = static_cast<Size_t>(h);
    v.tail[c] = static_cast<Size_t>(t);
  }
  zero(arrivals, v.spans);
  if (state.expected) *state.expected = false;
  return true;
}

template <typename Size_t>
template <typename Moves>
bool FloatingSpanHostOps<Size_t>::reserve_packed_(FloatingSpanState<Size_t>& state, Moves& slides) {
  auto const& v = state.view;
  std::size_t const spans = v.spans;
  auto* const starts = v.starts;
  auto* const sizes = v.sizes;
  auto* const arrivals = state.arrivals;
  fold_reservations_(state);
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
      while (a > head + tail && detail::floating_slide_next(v, c, slides)) ++tail;
      if (a > head + tail) return short_of_room();
      auto const [h, t] = split_arrivals(a, head, tail);
      v.head[c] = static_cast<Size_t>(h);
      v.tail[c] = static_cast<Size_t>(t);
      pos = std::size_t{starts[c]} + n + t;
    } else {
      std::size_t room = next_start(c) - pos;
      while (a > room && detail::floating_slide_next(v, c, slides)) ++room;
      if (a > room) return short_of_room();
      // its old place if it still fits there, else the room's start: not the room's middle, as
      //  a run of empty spans would halve the room at each one
      std::size_t const own = max_of(std::size_t{starts[c]}, pos);
      starts[c] = static_cast<Size_t>(own + a <= pos + room ? own : pos);
      v.tail[c] = static_cast<Size_t>(a);
      pos = std::size_t{starts[c]} + a;
    }
  }
  zero(arrivals, spans);
  if (state.expected) *state.expected = false;
  return true;
}

template <typename Size_t>
template <typename Moves>
void FloatingSpanHostOps<Size_t>::layout(FloatingSpanState<Size_t>& state, Size_t const* const gaps,
                                         Moves& moves) {
  auto& v = state.view;
  auto* const arrivals = state.arrivals;
  // each span's room: its expected arrivals and its reservations not claimed yet
  auto const room = [&](std::size_t const k) {
    return std::size_t{arrivals[k]} + v.head[k] + v.tail[k];
  };
  // checked before anything changes: every place within what Size_t holds (throws
  //  std::length_error), the moves' memory taken (one per span at most): a failure leaves the
  //  layout as it was. Summed in Size_t: past it is an overflow, room(k)'s after it within it
  Size_t end = 0;
  for (std::size_t k = 0; k < v.spans; ++k)
    if (add_overflows(end, v.sizes[k], end) || add_overflows(end, arrivals[k], end) ||
        add_overflows(end, v.head[k], end) || add_overflows(end, v.tail[k], end) ||
        (gaps && add_overflows(end, gaps[k], end)))
      throw std::length_error("FloatingSpanLayout::layout: the block past Size_t");
  moves.reserve(moves.size() + v.spans);
  if (state.placement == FloatingSpanPlacement::regions) {
    std::size_t pos = 0;
    for (std::size_t k = 0; k < v.spans; ++k) {
      std::size_t const n = v.sizes[k], r = room(k);
      std::size_t const region = n + r + (gaps ? std::size_t{gaps[k]} : 0);
      auto const start = static_cast<Size_t>(pos + (region - n) / 2);
      if (n > 0) moves.push_back({v.starts[k], start, static_cast<Size_t>(n)});
      state.regions[k] = static_cast<Size_t>(pos);
      v.starts[k] = start;
      v.head[k] = v.tail[k] = 0;
      arrivals[k] = static_cast<Size_t>(r);
      pos += region;
    }
    state.regions[v.spans] = static_cast<Size_t>(pos);
    v.capacity = pos;
    *state.capacity = pos;
    *state.regions_laid = true;
    if (state.expected) *state.expected = true;
    [[maybe_unused]] bool const fits = reserve_in_regions_(state);  // each region holds its own
    return;
  }
  std::size_t pos = 0;
  for (std::size_t k = 0; k < v.spans; ++k) {
    std::size_t const n = v.sizes[k], r = room(k);
    if (n > 0) moves.push_back({v.starts[k], static_cast<Size_t>(pos), static_cast<Size_t>(n)});
    v.starts[k] = static_cast<Size_t>(pos);
    v.head[k] = 0;
    v.tail[k] = static_cast<Size_t>(r);
    pos += n + r + (gaps ? std::size_t{gaps[k]} : 0);
    arrivals[k] = 0;
  }
  v.capacity = pos;
  *state.capacity = pos;
  if (state.expected) *state.expected = false;
}

}  // namespace mkn::kul

#endif /* MKN_KUL_SPAN_FLOATING_HPP_ */
