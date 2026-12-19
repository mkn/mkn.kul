# `mkn/kul/precision.hpp` — Reduced Precision Storage

**Namespace:** `mkn::kul`

Values stored in fewer bytes, read as `double` and written from `double`: all arithmetic stays in
`double`, only the stored representation loses precision. Encoding rounds to nearest (ties to
even) and `encode(decode(x)) == x` bitwise. Every type is `constexpr`, callable on a device
(`MKN_KUL_FN_SIG_ALL`) and trivially copyable, so device buffers, messages and files take it as
raw bytes. Little endian only (`static_assert`).

| Type | Bytes | Holds |
|------|-------|-------|
| `FixedPoint<Bytes>` | 1-6 | an unsigned fixed point in [0, 1), steps of 2^-(8 Bytes) |
| `TruncatedDouble<Bytes>` | 2-8 | a double's top bytes: sign, exponent, 8 Bytes - 12 mantissa bits; 8 is a double |
| `PrecisionArray<T, N>` | N sizeof(T) | N values stored as `T` (any of the above or a plain type) |

```cpp
mkn::kul::FixedPoint<6> delta = .3;     // 6 bytes, error <= 2^-49
mkn::kul::TruncatedDouble<6> v = -1.7;  // 6 bytes, relative error <= 2^-37
double const x = delta + v;             // reads as double
v *= 2;                                 // through double, re-encoded

mkn::kul::PrecisionArray<mkn::kul::TruncatedDouble<6>, 3> vs{std::array{1., 2., 3.}};
vs[0] = 4.;                             // elements are their own write proxies
std::array<double, 3> const out = vs;
```

- `FixedPoint` clamps to [0, 1 - 2^-(8 Bytes)]: a value rounding up to 1 never wraps to 0;
  negatives and NaN store 0. More than 6 bytes would not decode exactly into a double.
- `TruncatedDouble` keeps the whole exponent: a double's range, infinities included; rounding up
  past the largest value gives infinity.
- Storage words (`words`) are `uint16_t` for an even `Bytes` (`alignof` 2), else `uint8_t`,
  accessed element-wise: `char` stores and `memcpy` alias everything, making the compiler reload
  the doubles around them.
- `PrecisionArray` has `std::array<T, N>`'s layout, converts from and to `std::array` of its
  real type and from any other `PrecisionArray<U, N>`. `==` compares values exactly (identity,
  not closeness): mixed precisions are equal only where both represent the value.
- `real_type_t<T>`: `double` for the types above, else `T`.
