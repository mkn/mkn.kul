
#include "test_common.hpp"

#include "mkn/kul/limits.hpp"

#include <cstdint>
#include <limits>

// every platform's: windows.h's and sys/param.h's, defined after the includes so only the calls
//  below see them, as callers including windows.h after mkn.kul do
#define min(a, b) error_min_macro
#define max(a, b) error_max_macro
#define MIN(a, b) error_MIN_macro
#define MAX(a, b) error_MAX_macro

static_assert(mkn::kul::max_v<std::uint8_t> == 255);
static_assert(mkn::kul::min_v<std::int8_t> == -128);
static_assert(mkn::kul::lowest_v<double> < 0);
static_assert(mkn::kul::min_v<double> > 0);  // the smallest normal, as numeric_limits
static_assert(mkn::kul::max_of(1, 3, 2) == 3);
static_assert(mkn::kul::max_of<std::uint16_t>() == 65535);
static_assert(mkn::kul::max_of(std::int8_t{3}) == 127);  // the value's type's
static_assert(mkn::kul::min_of(std::int8_t{3}) == -128);
static_assert(mkn::kul::min_of<double>() == mkn::kul::min_v<double>);
static_assert(mkn::kul::min_of(3, 1, 2) == 1);

TEST(Limits, maxOfMinOf) {
  EXPECT_EQ(mkn::kul::max_of(1.5, -2.), 1.5);
  EXPECT_EQ(mkn::kul::min_of(1.5, -2.), -2.);
  EXPECT_EQ(mkn::kul::max_of(std::size_t{4}, std::size_t{9}, std::size_t{7}), 9u);

  struct Keyed {
    int key, id;
    bool operator<(Keyed const& that) const { return key < that.key; }
  };
  // ties: the first, as std::max / std::min
  EXPECT_EQ(mkn::kul::max_of(Keyed{1, 0}, Keyed{1, 1}).id, 0);
  EXPECT_EQ(mkn::kul::min_of(Keyed{1, 0}, Keyed{1, 1}).id, 0);
  EXPECT_EQ(mkn::kul::max_v<std::int64_t>, (std::numeric_limits<std::int64_t>::max)());
}

#undef min
#undef max
#undef MIN
#undef MAX
