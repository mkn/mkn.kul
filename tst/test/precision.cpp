
#include "test_common.hpp"

#include "mkn/kul/precision.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <sstream>
#include <type_traits>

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

// constant evaluation
static_assert(static_cast<double>(FixedPoint<6>{.25}) == .25);
static_assert(static_cast<double>(TruncatedDouble<4>{-2.5}) == -2.5);
static_assert(static_cast<double>(PrecisionArray<FixedPoint<2>, 2>{std::array{.5, .75}}[1]) == .75);

template <typename Storage, typename Dist>
void check_round_trip(Dist dist, double const max_error, bool const relative) {
  std::mt19937_64 gen{1};
  double error_sum = 0, max_seen = 0;
  std::size_t constexpr N = 200'000;
  for (std::size_t i = 0; i < N; ++i) {
    double const x = dist(gen);
    Storage const s = x;
    double const d = s;
    ASSERT_EQ(Storage{d}.words, s.words) << x;  // decoded values encode back exactly
    double const error = relative ? (d - x) / std::abs(x) : d - x;
    error_sum += error;
    max_seen = (std::max)(max_seen, std::abs(error));
  }
  EXPECT_LE(max_seen, max_error);
  EXPECT_LT(std::abs(error_sum / N), max_error * 1e-2);  // nearest: no bias
}

template <std::size_t... Bytes>
void fixed_point_round_trips(std::index_sequence<Bytes...>) {
  std::uniform_real_distribution<double> unit{0, 1};
  // half a step, a whole one within half a step of 1 (the clamp)
  (check_round_trip<FixedPoint<Bytes + 1>>(unit, std::ldexp(1., -8 * int(Bytes + 1)), false), ...);
}

template <std::size_t... Bytes>
void truncated_round_trips(std::index_sequence<Bytes...>) {
  std::uniform_real_distribution<double> v{-10, 10};
  // 8 * B - 12 mantissa bits: half an ulp relative
  (check_round_trip<TruncatedDouble<Bytes + 2>>(v, std::ldexp(1., 12 - 8 * int(Bytes + 2)), true),
   ...);
}

}  // namespace

TEST(Precision, fixedPointRoundTrips) { fixed_point_round_trips(std::make_index_sequence<6>{}); }

TEST(Precision, truncatedDoubleRoundTrips) { truncated_round_trips(std::make_index_sequence<6>{}); }

TEST(Precision, truncatedDouble8IsADouble) {
  std::mt19937_64 gen{2};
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
  EXPECT_EQ(static_cast<double>(T6{(limits::min)()}), (limits::min)());  // smallest normal: exact
  EXPECT_EQ(static_cast<double>(T6{(limits::max)()}), limits::infinity());  // rounds up past max
  double const largest = std::ldexp(2. - std::ldexp(1., -36), 1023);        // largest 6 byte value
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
