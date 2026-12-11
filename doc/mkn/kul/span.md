# `mkn/kul/span.hpp` — Span Containers

**Namespace:** `mkn::kul`

## Type trait `is_span_like`

```cpp
template <typename T, typename data_fn = void, typename size_fn = void>
struct is_span_like : std::false_type {};

template <typename T>
auto constexpr is_span_like_v = is_span_like<T>::value;
```

Specialize `is_span_like<T>` to make a custom type constructible from / assignable to `Span`.

## class `Span<T, Size_t>`

Non-owning view over a contiguous range. Its accessors are `MKN_KUL_FN_SIG_ALL`: host and device
code when mkn.gpu defines that.

`Size_t` (here and in the other span types) is a parameter for device code: CUDA's atomics take
`unsigned int` or `unsigned long long`, not `std::size_t` (`unsigned long` on Linux), so a size
updated atomically on a device (`size_address()`) is one of those.

```cpp
template <typename T, typename Size_t = std::size_t>
class Span {
public:
  using value_type = std::decay_t<T>;

  Span();
  Span(T* ptr_, Size_t s_);

  // Construct from any span-like container
  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  Span(C& c);

  // shallow, as std::span: a const Span still writes its elements; read only: as_const(span)
  T& operator[](Size_t i) const;
  T* data()  const;
  T* begin() const;
  T* end()   const;

  Size_t const& size() const;

  void  set_data(T* ptr);         // pointed elsewhere
  void  set_size(Size_t s);         // e.g. values appended past it
  Size_t* size_address();           // for atomic updates of the size
  // both at once: span = {ptr, size};

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  void  reset(C& c);

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  auto& operator=(C& c);
};

// a read only view of span
template <typename T, typename Size_t>
Span<T const, Size_t> as_const(Span<T, Size_t> const& span);
```

## class `SpanSet<T, Size_t>`

Non-owning view of spans anywhere in memory (separate allocations, or one buffer's parts): each span
a pointer and a size.

```cpp
template <typename T, typename Size_t = std::size_t>
class SpanSet {
public:
  using value_type = T;
  using span_type  = Span<T, Size_t>;

  SpanSet();
  SpanSet(std::vector<span_type> spans);

  void push_back(span_type span);

  span_type operator[](std::size_t i) const;
  auto begin() const;                  // over the spans
  auto end()   const;

  Size_t const& size()  const;           // the values of every span
  std::size_t spans() const;           // how many spans
};
```

## Owning views

```cpp
// a Span over owner's values, owner kept alive by the shared_ptr
template <typename T, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<Span<T, Size_t>> owned_span(Owner owner);

// spans of sizes in turn over owner's values, owner kept alive by the shared_ptr; throws
//  std::out_of_range if the sizes exceed the owner
template <typename T, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<SpanSet<T, Size_t>> owned_span_set(Owner owner, std::vector<Size_t> const& sizes);
```

`Owner` is any span-like type (`data()`, `size()`): a `std::vector` of any allocator, so the view
owns its values, or a handle on memory owned elsewhere. The shared_ptr owns the owner and points at
the view (shared_ptr's aliasing constructor): callers see a `Span` / `SpanSet` either way. `T` may
be const. One buffer of runtime sized spans (e.g. a message per rank):

```cpp
auto set = mkn::kul::owned_span_set<double>(std::vector<double>(n), sizes);
```

## Nested spans: `NestedSpanLayout<depth, Size_t>`, `NestedSpanSet<T, depth, Size_t>`

A tree of spans over one block, `depth` levels with the leaves the last (e.g. fields, then
patches, then tiles). The layout holds the structure, no memory: each leaf at an offset aligned to
`align` values after the previous, a node the span from its first leaf's start to its last's end.
`NestedSpanSet` views a block through a layout; one layout serves any block (`over`).

```cpp
template <std::size_t depth, typename Size_t = std::size_t>
class NestedSpanLayout {
public:
  // fanout[l][i]: node i of level l's children (level l + 1); leaves: each leaf's size.
  //  std::invalid_argument if a level's fanout does not cover the level below, or align is 0
  NestedSpanLayout(std::array<std::vector<Size_t>, depth - 1> const& fanout,
                   std::vector<Size_t> const& leaves, Size_t align = 1);

  std::size_t nodes(std::size_t l) const;
  std::pair<std::size_t, std::size_t> children(std::size_t l, std::size_t i) const;  // [first, last)
  Size_t offset(std::size_t l, std::size_t i) const;  // empty node: where its leaves would be
  Size_t size(std::size_t l, std::size_t i) const;
  Size_t size() const;                                // the last leaf's end
};

template <typename T, std::size_t depth, typename Size_t = std::size_t>
class NestedSpanSet {
public:
  NestedSpanSet(T* base, std::shared_ptr<NestedSpanLayout<depth, Size_t> const> layout);

  Span<T, Size_t> span(std::size_t l, std::size_t i) const;  // node i of level l
  Span<T, Size_t> at(auto... path) const;  // i0 of level 0, then each a child of the one before
  NestedSpanSet over(T* base) const;     // the same layout over other memory
  T* data() const;
  Size_t size() const;
};

// owning: throws std::out_of_range if the layout exceeds the owner
template <typename T, std::size_t depth, typename Size_t = std::size_t, typename Owner>
std::shared_ptr<NestedSpanSet<T, depth, Size_t>> owned_nested_span_set(
    Owner owner, std::shared_ptr<NestedSpanLayout<depth, Size_t> const> layout);
```

## Free functions

```cpp
// whether a and b share any byte of memory (an empty span shares none), element types free to differ
template <typename T0, typename S0, typename T1, typename S1>
bool overlap(Span<T0, S0> const& a, Span<T1, S1> const& b);
```

```cpp
template <typename Container, typename Size_t = std::size_t>
auto to_span(Container& c);   // Span<element of c.data(), Size_t>: const kept
```
