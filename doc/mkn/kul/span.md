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

## class `Span<T, SIZE>`

Non-owning view over a contiguous range. Its accessors are `MKN_KUL_FN_SIG_ALL`: host and device
code when mkn.gpu defines that.

```cpp
template <typename T, typename SIZE = size_t>
class Span {
public:
  using value_type = std::decay_t<T>;

  Span();
  Span(T* ptr_, SIZE s_);

  // Construct from any span-like container
  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  Span(C& c);

  auto&       operator[](SIZE i);
  auto const& operator[](SIZE i) const;

  auto  data();
  auto  data()  const;
  T const* cdata() const;
  auto  begin();
  auto  begin() const;
  auto  end();
  auto  end()   const;

  SIZE const& size() const;

  void  set_data(T* ptr);         // pointed elsewhere
  void  set_size(SIZE s);         // e.g. values appended past it
  SIZE* size_address();           // for atomic updates of the size
  // both at once: span = {ptr, size};

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  void  reset(C& c);

  template <typename C, std::enable_if_t<is_span_like_v<C>, bool> = 0>
  auto& operator=(C& c);
};
```

## class `SpanSet<T, SIZE>`

Non-owning view of spans anywhere in memory (separate allocations, or one buffer's parts): each span
a pointer and a size.

```cpp
template <typename T, typename SIZE = size_t>
class SpanSet {
public:
  using value_type = T;
  using span_type  = Span<T, SIZE>;

  SpanSet();
  SpanSet(std::vector<span_type> spans);

  void push_back(span_type span);

  span_type operator[](std::size_t i) const;
  auto begin() const;                  // over the spans
  auto end()   const;

  SIZE const& size()  const;           // the values of every span
  std::size_t spans() const;           // how many spans
};
```

## Owning views

```cpp
// a Span over owner's values, owner kept alive by the shared_ptr
template <typename T, typename SIZE = size_t, typename Owner>
std::shared_ptr<Span<T, SIZE>> owned_span(Owner owner);

// spans of sizes in turn over owner's values, owner kept alive by the shared_ptr; throws
//  std::out_of_range if the sizes exceed the owner
template <typename T, typename SIZE = size_t, typename Owner>
std::shared_ptr<SpanSet<T, SIZE>> owned_span_set(Owner owner, std::vector<SIZE> const& sizes);
```

`Owner` is any span-like type (`data()`, `size()`): a `std::vector` of any allocator, so the view
owns its values, or a handle on memory owned elsewhere. The shared_ptr owns the owner and points at
the view (shared_ptr's aliasing constructor): callers see a `Span` / `SpanSet` either way. `T` may
be const. One buffer of runtime sized spans (e.g. a message per rank):

```cpp
auto set = mkn::kul::owned_span_set<double>(std::vector<double>(n), sizes);
```

## Free function

```cpp
template <typename Container, typename SIZE = size_t>
auto to_span(Container& c);   // Span<element of c.data(), SIZE>: const kept
```
