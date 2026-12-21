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

## Half types: where they exist

A half (IEEE-754 binary16) as a real type, `Real` of `FixedPoint` / `Truncated`, depends on the
compiler and target. `__FLT16_MANT_DIG__` is predefined by gcc and clang where the target has
`_Float16` (its value, 11, is the mantissa's digits); C++23's extended floating point types
(`<stdfloat>`, P1467) are optional, present where `__STDCPP_FLOAT16_T__` /
`__STDCPP_BFLOAT16_T__` are defined.

| | `_Float16` (`__FLT16_MANT_DIG__`) | `__bf16` (`__BFLT16_MANT_DIG__`) | C++23 `std::float16_t`, `std::bfloat16_t` |
|---|---|---|---|
| gcc (14) | yes, C++20 too | yes | yes: `_Float16` and `__bf16`, with `std::numeric_limits` and `<<` |
| clang (22) | yes (x86, AArch64, CUDA device) | the type, no macro | no (`__STDCPP_FLOAT16_T__` not defined) |
| hipcc (ROCm 7.1) | yes, device code too | | |
| MSVC | no | no | no |
| nvcc (13.5) | host code only (the macro is the host compiler's); device code refuses it, so no kul precision type of it (their functions are host + device) | | no; `__half`, `__nv_bfloat16` (`cuda_fp16.h`, `cuda_bf16.h`) instead, no `std::numeric_limits` |

`mkn/kul/lang/cpp/compiler/def/half.hpp` (included by `precision.hpp`) names the compiler's own
types where the table has them: `mkn::kul::float16` (`_Float16`) with `MKN_KUL_HAVE_FLOAT16`,
`mkn::kul::bfloat16` (`__bf16`) with `MKN_KUL_HAVE_BFLOAT16`, each macro 1 where the type is
declared and 0 where not (defined 0 before including mkn.kul: not declared). clang's `__bf16` has
no macro: detected from clang 17 on x86-64, AArch64 and NVPTX / AMDGPU device code, not on Apple
clang, and not on the MSVC ABI (`*-windows-msvc`): there converting to it calls compiler-rt's
`__truncsfbf2`, which the MSVC linkers do not link by default, nor with libstdc++ before 13: the
libgcc clang links with it has no `__truncsfbf2` (since GCC 13). Under nvcc both are the host
compiler's, for host code only.

How each reaches `RealBits<Real>::digits`:

- `std::float16_t` / `std::bfloat16_t`: `std::numeric_limits` (gcc's C++23 specialises it);
  `std::float16_t` is `_Float16` there
- `mkn::kul::float16`: `__FLT16_MANT_DIG__`, `mkn::kul::bfloat16`: 8 (no `std::numeric_limits`
  for them before C++23)
- library halves (`half_float::half`): their `std::numeric_limits`
- CUDA's `__half`, any other: specialise `mkn::kul::RealBits` (`digits` = 11 for a half, 8 for
  bfloat16); `FixedPoint<1, __half>` and `Truncated<__half, 1>` run in kernels (nvcc and clang
  CUDA). nvcc needs `--expt-relaxed-constexpr` (as mkn.gpu's nvcc settings): `std::array`'s
  `constexpr` members are host only to it
- MSVC: no half, `double` and `float` only

A half type is storage first: arithmetic on it is native only where the hardware has it
(x86 with AVX512-FP16, ARMv8.2-A FP16, GPUs); elsewhere the compiler computes in `float` and
rounds back to half. Storage is 2 bytes either way.

`bfloat16` needs no compiler support as storage: `TruncatedFloat<2>` is bfloat16 from plain
integer operations on a `float`, decoded to `float`, on every compiler.

