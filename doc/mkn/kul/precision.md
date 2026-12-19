# `mkn/kul/precision.hpp` — Reduced Precision Storage

**Namespace:** `mkn::kul`

Values stored in fewer bytes, read as their real type (`double`, `float`, a half) and written
from it: all arithmetic stays in the real type, only the stored representation loses precision.
Encoding rounds to nearest (ties to even) and `encode(decode(x)) == x` bitwise. Every type is
`constexpr`, callable on a device (`MKN_KUL_FN_SIG_ALL`) and trivially copyable, so device
buffers, messages and files take it as raw bytes. Little endian only (`static_assert`).

| Type | Bytes | Holds |
|------|-------|-------|
| `FixedPoint<Bytes, Real = double>` | double 1-6, float 1-3, half 1 | an unsigned fixed point in [0, 1), steps of 2^-(8 Bytes) |
| `Truncated<Real, Bytes>` | double 2-8, float 2-4, half 1-2 | Real's top bytes: sign, exponent, leading mantissa; `sizeof(Real)` is Real |
| `TruncatedDouble<Bytes>`, `TruncatedFloat<Bytes>` | | `Truncated<double, Bytes>`, `Truncated<float, Bytes>` |
| `PrecisionArray<T, N>` | N sizeof(T) | N values stored as `T` (any of the above or a plain type) |

```cpp
mkn::kul::FixedPoint<6> delta = .3;          // 6 bytes, error <= 2^-49
mkn::kul::TruncatedDouble<6> v = -1.7;       // 6 bytes, relative error <= 2^-37
double const x = delta + v;                  // reads as double
v *= 2;                                      // through double, re-encoded

mkn::kul::FixedPoint<2, float> d32 = .3f;    // decoded to float
mkn::kul::TruncatedFloat<2> bf16 = 1.7f;     // bfloat16

mkn::kul::PrecisionArray<mkn::kul::TruncatedDouble<6>, 3> vs{std::array{1., 2., 3.}};
vs[0] = 4.;                                  // elements are their own write proxies
std::array<double, 3> const out = vs;
```

- `FixedPoint` clamps to [0, 1 - 2^-(8 Bytes)]: a value rounding up to 1 never wraps to 0;
  negatives and NaN store 0. Its bits are at most Real's mantissa digits: every step is exact in
  Real. Every operation of an encode is exact, the rounding done by hand: the same result in any
  floating point rounding mode (`fesetround`).
- `Truncated` keeps the whole exponent: Real's range, infinities included; rounding up past the
  largest value gives infinity; a NaN stays a NaN (quiet). `TruncatedFloat<2>` is bfloat16 (the
  same bits as the compiler's `__bf16` conversion), `Truncated<_Float16, 1>` FP8 E5M2.
- Real types: `RealBits<Real>::digits` (the mantissa's, implicit bit included) from
  `std::numeric_limits` for IEEE-754 binary types (`double`, `float`, half types specialising it:
  `half_float::half`, C++23's `std::float16_t`), and `_Float16` where the compiler has it (no
  `std::numeric_limits` for it before C++23). Specialise `RealBits` for another (CUDA's `__half`).
  Class type reals (`half_float::half`) need no `constexpr` construction: run time only for them.
  Halves print as floats.
- Storage words (`words`) are `uint16_t` for an even `Bytes` (`alignof` 2), else `uint8_t`,
  accessed element-wise: `char` stores and `memcpy` alias everything, making the compiler reload
  the reals around them.
- `PrecisionArray` has `std::array<T, N>`'s layout, of reals only (not integral types), converts
  from and to `std::array` of its real type and from and to any other `PrecisionArray<U, N>`
  (each element decoded to its own real type first). `==` compares values exactly (identity,
  not closeness): mixed precisions are equal only where both represent the value.
- `real_type_t<T>`: `T::real_type` for the types above, else `T`.
