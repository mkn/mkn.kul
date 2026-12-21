
#include "test_common.hpp"

#include "mkn/kul/limits.hpp"
#include "mkn/kul/precision.hpp"
#include "mkn/kul/time.hpp"

#include <array>
#include <cfenv>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>

#if MKN_KUL_HAVE_FLOAT16
// a class type half, as half_float::half: constructed at run time only, converting through float
struct ClassHalf {
  ClassHalf() = default;
  ClassHalf(float const f) : h{static_cast<mkn::kul::float16>(f)} {}
  operator float() const { return h; }
  mkn::kul::float16 h;
};
static_assert(sizeof(ClassHalf) == 2 and std::is_trivially_copyable_v<ClassHalf>);

template <>
struct mkn::kul::RealBits<ClassHalf> {  // as CUDA's __half would need
  static constexpr std::uint32_t digits = 11;
};
#endif

namespace {

using mkn::kul::FixedPoint;
using mkn::kul::PrecisionArray;
using mkn::kul::TruncatedDouble;

static_assert(sizeof(FixedPoint<6>) == 6 and alignof(FixedPoint<6>) == 2);
static_assert(sizeof(FixedPoint<3>) == 3 and alignof(FixedPoint<3>) == 1);
static_assert(sizeof(TruncatedDouble<6>) == 6 and alignof(TruncatedDouble<6>) == 2);
static_assert(sizeof(TruncatedDouble<5>) == 5 and alignof(TruncatedDouble<5>) == 1);
static_assert(sizeof(PrecisionArray<TruncatedDouble<6>, 3>) == 18);
static_assert(std::is_trivially_copyable_v<FixedPoint<6>>);
static_assert(std::is_trivially_copyable_v<TruncatedDouble<7>>);
static_assert(std::is_trivially_copyable_v<PrecisionArray<FixedPoint<6>, 3>>);
static_assert(std::is_same_v<mkn::kul::real_type_t<FixedPoint<2>>, double>);
static_assert(std::is_same_v<mkn::kul::real_type_t<float>, float>);
static_assert(std::is_same_v<mkn::kul::real_type_t<FixedPoint<2, float>>, float>);
static_assert(sizeof(FixedPoint<2, float>) == 2 and sizeof(mkn::kul::TruncatedFloat<3>) == 3);
static_assert(static_cast<float>(mkn::kul::TruncatedFloat<2>{1.5f}) == 1.5f);

// constant evaluation
static_assert(static_cast<double>(FixedPoint<6>{.25}) == .25);
static_assert(static_cast<double>(TruncatedDouble<4>{-2.5}) == -2.5);
static_assert(static_cast<double>(PrecisionArray<FixedPoint<2>, 2>{std::array{.5, .75}}[1]) == .75);

// a new seed each run, more values covered over runs; traced where used, a failure prints it
std::uint64_t seed() {
  static std::uint64_t const s = mkn::kul::Now::MILLIS();
  return s;
}

template <typename Storage, typename Dist>
void check_round_trip(Dist dist, double const max_error, bool const relative) {
  using Real = typename Storage::real_type;
  SCOPED_TRACE("seed " + std::to_string(seed()));
  std::mt19937_64 gen{seed()};
  double error_sum = 0, max_seen = 0;
  std::size_t constexpr N = 200'000;
  for (std::size_t i = 0; i < N; ++i) {
    auto const x = static_cast<Real>(dist(gen));
    Storage const s = x;
    Real const d = s;
    ASSERT_EQ(Storage{d}.words, s.words) << double(x);  // decoded values encode back exactly
    double const error = relative ? (double(d) - double(x)) / std::abs(double(x))  //
                                  : double(d) - double(x);
    error_sum += error;
    max_seen = mkn::kul::max_of(max_seen, std::abs(error));
  }
  EXPECT_LE(max_seen, max_error);
  EXPECT_LT(std::abs(error_sum / N), max_error * 1e-2);  // nearest: no bias
}

// half a step, a whole one within half a step of 1 (the clamp)
template <typename Real, std::size_t... Bytes>
void fixed_point_round_trips(std::index_sequence<Bytes...>) {
  std::uniform_real_distribution<double> unit{0, 1};
  (check_round_trip<FixedPoint<Bytes + 1, Real>>(unit, std::ldexp(1., -8 * int(Bytes + 1)), false),
   ...);
}

// 8 * B - sign_and_exponent + 1 mantissa bits: an ulp relative at most (half of one in [1, 2))
template <typename Real, std::size_t... Bytes>
void truncated_round_trips(std::index_sequence<Bytes...>) {
  std::uniform_real_distribution<double> v{-10, 10};
  int constexpr fixed = int(mkn::kul::Truncated<Real, sizeof(Real)>::real_bits::sign_and_exponent);
  (check_round_trip<mkn::kul::Truncated<Real, Bytes + 2>>(
       v, std::ldexp(1., fixed - 8 * int(Bytes + 2)), true),
   ...);
}

}  // namespace

TEST(Precision, fixedPointRoundTrips) {
  fixed_point_round_trips<double>(std::make_index_sequence<6>{});
  fixed_point_round_trips<float>(std::make_index_sequence<3>{});
}

TEST(Precision, truncatedRoundTrips) {
  truncated_round_trips<double>(std::make_index_sequence<6>{});
  truncated_round_trips<float>(std::make_index_sequence<2>{});  // 2, 3 bytes
}

TEST(Precision, truncatedFloat2IsBfloat16) {
  using mkn::kul::TruncatedFloat;
  static_assert(sizeof(TruncatedFloat<2>) == 2);
  EXPECT_EQ(TruncatedFloat<2>{1.f}.words[0], 0x3f80);
  EXPECT_EQ(TruncatedFloat<2>{-2.f}.words[0], 0xc000);
  EXPECT_EQ(static_cast<float>(TruncatedFloat<2>{1.00390625f}), 1.f);        // a tie: to even
  EXPECT_EQ(static_cast<float>(TruncatedFloat<2>{1.01171875f}), 1.015625f);  // a tie: to even
#if MKN_KUL_HAVE_BFLOAT16
  SCOPED_TRACE("seed " + std::to_string(seed()));
  std::mt19937_64 gen{seed()};
  std::uniform_real_distribution<float> v{-1e6f, 1e6f};
  for (std::size_t i = 0; i < 10'000; ++i) {  // the compiler's own conversion
    float const x = v(gen);
    EXPECT_EQ(TruncatedFloat<2>{x}.words[0],
              std::bit_cast<std::uint16_t>(static_cast<mkn::kul::bfloat16>(x)))
        << x;
  }
#endif
  EXPECT_EQ(static_cast<float>(TruncatedFloat<4>{1.f / 3}), 1.f / 3);  // 4 bytes: a float
}

#if MKN_KUL_HAVE_BFLOAT16
TEST(Precision, bfloat16) {  // the compiler's bfloat16 as the real type
  using B = mkn::kul::bfloat16;
  static_assert(mkn::kul::RealBits<B>::digits == 8);
  EXPECT_EQ(static_cast<float>(B(FixedPoint<1, B>{B(.5f)})), .5f);
  EXPECT_EQ(static_cast<float>(B(mkn::kul::Truncated<B, 2>{B(1.0078125f)})), 1.0078125f);
}
#endif

#if MKN_KUL_HAVE_FLOAT16
TEST(Precision, half) {
  using H = mkn::kul::float16;
  static_assert(sizeof(mkn::kul::Truncated<H, 1>) == 1);
  EXPECT_EQ((mkn::kul::Truncated<H, 1>{H(1)}.words[0]), 0x3c);        // FP8 E5M2
  EXPECT_EQ(float(H(mkn::kul::Truncated<H, 1>{H(57344)})), 57344.f);  // E5M2's largest finite
  EXPECT_EQ(float(H(mkn::kul::Truncated<H, 1>{H(1.25)})), 1.25f);
  EXPECT_EQ(float(H(mkn::kul::Truncated<H, 1>{H(1.125)})), 1.f);          // a tie: to even
  EXPECT_EQ(float(H(mkn::kul::Truncated<H, 2>{H(0.1)})), float(H(0.1)));  // 2 bytes: a half
  for (int i = 0; i < 256; ++i) {  // every step of a 1 byte fixed point, exact in a half
    H const x = H(i) / H(256);
    EXPECT_EQ(float(H(FixedPoint<1, H>{x})), float(x));
  }
  EXPECT_EQ(float(H(FixedPoint<1, H>{H(1)})), 255.f / 256);
}
#endif

#if MKN_KUL_HAVE_FLOAT16 && MKN_KUL_HAVE_BFLOAT16
static_assert(!(PrecisionArray<mkn::kul::float16, 1>{std::array{mkn::kul::float16(0)}} ==
                PrecisionArray<mkn::kul::bfloat16, 1>{std::array{mkn::kul::bfloat16(0x1p-30f)}}));
TEST(Precision, mixedHalvesCompareWidened) {  // 2^-30: a bfloat16, a float16 0
  PrecisionArray<mkn::kul::float16, 1> const h{std::array{mkn::kul::float16(0)}};
  PrecisionArray<mkn::kul::bfloat16, 1> const b{std::array{mkn::kul::bfloat16(0x1p-30f)}};
  EXPECT_FALSE(h == b);
  EXPECT_FALSE(b == h);
}
#endif

TEST(Precision, nanPayloadsStayNan) {
  for (std::uint64_t const bits : {0x7ff8000000000000ULL, 0xffffffffffffffffULL,
                                   0x7ff0000000000001ULL, 0x7fffffffffffffffULL}) {
    double const nan = std::bit_cast<double>(bits);
    EXPECT_TRUE(std::isnan(static_cast<double>(TruncatedDouble<2>{nan}))) << std::hex << bits;
    EXPECT_TRUE(std::isnan(static_cast<double>(TruncatedDouble<6>{nan}))) << std::hex << bits;
  }
  EXPECT_TRUE(std::isnan(
      static_cast<float>(mkn::kul::TruncatedFloat<2>{std::bit_cast<float>(0xffffffffU)})));
}

TEST(Precision, truncatedDouble8IsADouble) {
  SCOPED_TRACE("seed " + std::to_string(seed()));
  std::mt19937_64 gen{seed()};
  std::uniform_real_distribution<double> v{-1e300, 1e300};
  for (std::size_t i = 0; i < 1000; ++i) {
    double const x = v(gen);
    EXPECT_EQ(static_cast<double>(TruncatedDouble<8>{x}), x);
  }
}

TEST(Precision, fixedPointEdges) {
  double const top = FixedPoint<6>{1. - 1e-17};
  EXPECT_LT(top, 1.);
  EXPECT_EQ(top, 1. - std::ldexp(1., -48));
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{1.}), top);  // never wraps to 0
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{2.}), top);
  EXPECT_EQ(static_cast<double>(FixedPoint<1>{1. - 1e-3}), 1. - 1. / 256);
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{0.}), 0.);
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{-1e-17}), 0.);
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{std::nan("")}), 0.);
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{std::ldexp(1., -48)}), std::ldexp(1., -48));
  EXPECT_EQ(static_cast<double>(FixedPoint<6>{std::ldexp(1., -50)}), 0.);  // below half a step
  // ties to even: 1.5 steps -> 2, 2.5 steps -> 2
  EXPECT_EQ(static_cast<double>(FixedPoint<1>{1.5 / 256}), 2. / 256);
  EXPECT_EQ(static_cast<double>(FixedPoint<1>{2.5 / 256}), 2. / 256);
}

TEST(Precision, truncatedDoubleEdges) {
  using T6 = TruncatedDouble<6>;
  using limits = std::numeric_limits<double>;
  EXPECT_EQ(static_cast<double>(T6{0.}), 0.);
  EXPECT_TRUE(std::signbit(static_cast<double>(T6{-0.})));
  EXPECT_EQ(static_cast<double>(T6{1.}), 1.);
  EXPECT_EQ(static_cast<double>(T6{-2.5}), -2.5);
  EXPECT_EQ(static_cast<double>(T6{limits::infinity()}), limits::infinity());
  EXPECT_EQ(static_cast<double>(T6{-limits::infinity()}), -limits::infinity());
  EXPECT_TRUE(std::isnan(static_cast<double>(T6{limits::quiet_NaN()})));
  EXPECT_EQ(static_cast<double>(T6{mkn::kul::min_v<double>}),
            mkn::kul::min_v<double>);  // smallest normal: exact
  EXPECT_EQ(static_cast<double>(T6{mkn::kul::max_v<double>}),
            limits::infinity());                                      // rounds up past max
  double const largest = std::ldexp(2. - std::ldexp(1., -36), 1023);  // largest 6 byte value
  EXPECT_EQ(static_cast<double>(T6{largest}), largest);
  EXPECT_EQ(static_cast<double>(TruncatedDouble<2>{std::nextafter(2., 0.)}), 2.);  // carries
}

TEST(Precision, compoundAssignmentRoundsThroughDouble) {
  FixedPoint<2> f = .25;
  f += .25;
  EXPECT_EQ(static_cast<double>(f), .5);
  f *= .5;
  EXPECT_EQ(static_cast<double>(f), .25);
  TruncatedDouble<4> t = 3.;
  t -= 1.;
  t /= 4.;
  EXPECT_EQ(static_cast<double>(t), .5);
  EXPECT_EQ(t * 2., 1.);  // reads as a double
}

TEST(Precision, arrays) {
  PrecisionArray<FixedPoint<6>, 3> delta{std::array{.25, .5, .75}};
  PrecisionArray<double, 3> const exact{std::array{.25, .5, .75}};
  EXPECT_EQ(delta, exact);
  EXPECT_EQ(exact, delta);
  PrecisionArray<TruncatedDouble<6>, 3> const converted = delta;
  EXPECT_EQ(converted, delta);

  delta[1] = .125;
  EXPECT_EQ(static_cast<double>(delta[1]), .125);
  EXPECT_FALSE(delta == exact);
  std::array<double, 3> const out = delta;
  EXPECT_EQ(out, (std::array{.25, .125, .75}));

  PrecisionArray<TruncatedDouble<4>, 2> v{std::array{1. / 3, 0.}};
  EXPECT_FALSE(v == (PrecisionArray<double, 2>{std::array{1. / 3, 0.}}));  // not representable
  EXPECT_EQ(v, (PrecisionArray<double, 2>{std::array{static_cast<double>(v[0]), -0.}}));

  std::stringstream ss;
  ss << exact;
  EXPECT_EQ(ss.str(), "[0.25, 0.5, 0.75]");
}

#if MKN_KUL_HAVE_FLOAT16
TEST(Precision, classTypeHalf) {
  using H = ClassHalf;
  for (int i = 0; i < 256; ++i) {  // every step of a 1 byte fixed point, exact in a half
    H const x{static_cast<float>(i) / 256};
    EXPECT_EQ(float(H(FixedPoint<1, H>{x})), float(x));
  }
  EXPECT_EQ((mkn::kul::Truncated<H, 1>{H{1.f}}.words[0]), 0x3c);  // FP8 E5M2
  mkn::kul::Truncated<H, 1> t{H{1.25f}};
  t *= H{2.f};
  EXPECT_EQ(float(H(t)), 2.5f);

  // decoded to the half, then to float: one user conversion at a time
  PrecisionArray<mkn::kul::Truncated<H, 1>, 2> const halves{std::array{H{1.25f}, H{-3.f}}};
  PrecisionArray<float, 2> const floats = halves;
  EXPECT_EQ(floats[0], 1.25f);
  EXPECT_EQ(floats, halves);

  std::stringstream ss;
  ss << FixedPoint<1, H>{H{.5f}} << " " << halves;
  EXPECT_EQ(ss.str(), "0.5 [1.25, -3]");
}

TEST(Precision, halvesPrintAsFloats) {
  std::stringstream ss;
  ss << FixedPoint<1, mkn::kul::float16>{mkn::kul::float16(.25)} << " "
     << PrecisionArray<mkn::kul::Truncated<mkn::kul::float16, 2>, 1>{
            std::array{mkn::kul::float16(2)}};
  EXPECT_EQ(ss.str(), "0.25 [2]");
}
#endif

TEST(Precision, crossPrecisionAssignment) {
  PrecisionArray<TruncatedDouble<6>, 3> v;
  v = PrecisionArray<FixedPoint<6>, 3>{std::array{.25, .5, .75}};  // not ambiguous
  EXPECT_EQ(v, (PrecisionArray<double, 3>{std::array{.25, .5, .75}}));
  PrecisionArray<float, 3> f;
  f = v;
  EXPECT_EQ(f[2], .75f);
}

TEST(Precision, fixedPointRoundsToNearestInEveryRoundingMode) {
  int const mode = std::fegetround();
  for (int const round : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
    std::fesetround(round);
    double const volatile step = 1. / 256;  // computed at run time, under the mode
    EXPECT_EQ(static_cast<double>(FixedPoint<1>{1.5 * step}), 2 * step) << round;  // ties to even
    EXPECT_EQ(static_cast<double>(FixedPoint<1>{2.5 * step}), 2 * step) << round;
    EXPECT_EQ(static_cast<double>(FixedPoint<1>{2.6 * step}), 3 * step) << round;
    EXPECT_EQ(static_cast<double>(FixedPoint<1>{2.4 * step}), 2 * step) << round;
    EXPECT_EQ(static_cast<double>(FixedPoint<1>{255.5 * step}), 255 * step) << round;  // clamp
  }
  std::fesetround(mode);
}
