# `mkn/kul/generator.hpp` — Generator

**Namespace:** `mkn::kul`

## class `Generator<T>`

A coroutine's values one at a time: the coroutine `co_yield`s each `T` and suspends until the next
is asked for, so nothing is collected. A single pass input range (`std::ranges::view`): use it in
a range-for or a `std::views` pipeline, once. The role of C++23's `std::generator` for C++20.

```cpp
template <typename T>
class Generator : public std::ranges::view_interface<Generator<T>> {
 public:
  iterator begin();  // runs the coroutine to its first value
  std::default_sentinel_t end() const noexcept;
};
```

```cpp
mkn::kul::Generator<int> evens(int const n) {
  for (int i = 0; i < n; i += 2) co_yield i;
}

for (auto const i : evens(10)) std::cout << i;  // 02468
```

- Nothing runs until `begin()`; a coroutine's exception is rethrown from the `begin()` or `++`
  that resumed it.
- A yielded value lives in the coroutine until it resumes: copy it to keep it.
- Move only.
- A member function coroutine holds `this`: the object must outlive the walk over it (see
  [Tree](tree.md), whose `walk()` on a temporary moves the tree into the coroutine).
- Its own header: coroutines are host code, kept out of headers device builds include.
