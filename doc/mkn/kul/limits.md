# `mkn/kul/limits.hpp` — Limits and min / max under any platform's macros

**Namespace:** `mkn::kul`

`windows.h` defines `min(a, b)` and `max(a, b)` as macros, glibc's and BSD's `sys/param.h` define
`MIN(a, b)` and `MAX(a, b)`. A function-like macro only expands before a `(`, so the limits are
variable templates and the functions have names no header takes: no `(std::max)(...)` or
`NOMINMAX` needed.

```cpp
template <typename T> inline constexpr T max_v;     // (std::numeric_limits<T>::max)()
template <typename T> inline constexpr T min_v;     // (std::numeric_limits<T>::min)(): for floating
                                                    //  point the smallest positive normal
template <typename T> inline constexpr T lowest_v;  // std::numeric_limits<T>::lowest()

constexpr T max_of<T>();                                       // max_v<T>, device callable
constexpr T max_of(T const& value);                            // max_v<decltype(value)>
constexpr T max_of(T const& a, T const& b, T const&... more);  // the largest
// min_of likewise
```

With no argument or one, `max_of` / `min_of` give a type's limits (a value's type's for one).
With two or more they are `std::max` / `std::min`: the first of equal values, every argument of one
type (no silent conversions), returned by value.
