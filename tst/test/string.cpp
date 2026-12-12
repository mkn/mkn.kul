

#include "test_common.hpp"

#include "mkn/kul/string.hpp"

TEST(StringOperations, SplitByChar) {
  std::vector<std::string> v;
  mkn::kul::String::SPLIT("split - by - char - dash", '-', v);
  EXPECT_EQ((std::size_t)4, v.size());
  EXPECT_EQ("split ", v[0]);
  EXPECT_EQ(" by ", v[1]);
  EXPECT_EQ(" char ", v[2]);
  EXPECT_EQ(" dash", v[3]);
}

TEST(StringOperations, SplitByString) {
  std::vector<std::string> v;
  mkn::kul::String::SPLIT("split - by - char - dash", "-", v);
  EXPECT_EQ((std::size_t)4, v.size());
  EXPECT_EQ("split ", v[0]);
  EXPECT_EQ(" by ", v[1]);
  EXPECT_EQ(" char ", v[2]);
  EXPECT_EQ(" dash", v[3]);
}

TEST(StringOperations, SplitByEscapedChar) {
  std::vector<std::string> v;
  mkn::kul::String::ESC_SPLIT("split \\- by - char - dash", '-', v);
  EXPECT_EQ((std::size_t)3, v.size());
  EXPECT_EQ("split - by ", v[0]);
  EXPECT_EQ(" char ", v[1]);
  EXPECT_EQ(" dash", v[2]);
}

TEST(StringOperations, Words) {  // as written: nothing converted
  using mkn::kul::String;
  using V = std::vector<std::string>;
  EXPECT_EQ(String::WORDS(""), V{});
  EXPECT_EQ(String::WORDS(" \t\n "), V{});
  EXPECT_EQ(String::WORDS("a  b\tc\r\nd"), (V{"a", "b", "c", "d"}));
  EXPECT_EQ(String::WORDS("\"lib dir\" plain 'x y' \"\""), (V{"lib dir", "plain", "x y"}));
  EXPECT_EQ(String::WORDS("lib\\ dir"), V{"lib dir"});
  EXPECT_EQ(String::WORDS("C:\\SDK\\lib src/(.*)\\.cpp"), (V{"C:\\SDK\\lib", "src/(.*)\\.cpp"}));
  EXPECT_EQ(String::WORDS("mkn.kul{master}&./a/b https://github.com/mkn/mkn.kul"),
            (V{"mkn.kul{master}&./a/b", "https://github.com/mkn/mkn.kul"}));
  EXPECT_EQ(String::WORDS("'a\\ b' \"c\\\\d\""), (V{"a\\ b", "c\\\\d"}));  // literal in quotes
  EXPECT_EQ(String::WORDS("pre\"mid dle\"post"), V{"premid dlepost"});
  EXPECT_THROW(String::WORDS("'open"), mkn::kul::StringException);
}

TEST(StringOperations, Trim) {
  auto const trim = [](auto fn, std::string s) {
    fn(s);
    return s;
  };
  auto const left = [](std::string& s) { mkn::kul::String::TRIM_LEFT(s); };
  auto const right = [](std::string& s) { mkn::kul::String::TRIM_RIGHT(s); };
  auto const both = [](std::string& s) { mkn::kul::String::TRIM(s); };

  EXPECT_EQ(trim(left, "  a b  "), "a b  ");
  EXPECT_EQ(trim(right, "  a b  "), "  a b");
  EXPECT_EQ(trim(both, " \t a b \t "), "a b");
  for (auto const fn : {+left, +right, +both}) {  // all delimiters or empty
    EXPECT_EQ(trim(fn, ""), "");
    EXPECT_EQ(trim(fn, "   "), "");
  }
  std::string s = "xxaxx";
  mkn::kul::String::TRIM_LEFT(s, 'x');
  mkn::kul::String::TRIM_RIGHT(s, 'x');
  EXPECT_EQ(s, "a");
}

TEST(StringOperations, String_2_UInt16_t_invalid_tooLarge) {
  tryCatch(
      {// toolarge
       []() {
         mkn::kul::String::UINT16(std::to_string((std::numeric_limits<uint16_t>::max)() + 10));
       }},
      true);
}

TEST(StringOperations, String_2_UInt16_t_invalid_tooNegative) {
  tryCatch(
      {// tooNegative
       []() { mkn::kul::String::UINT16("-1"); }},
      true);
}

TEST(StringOperations, String_2_UInt16_t_invalid_hasLetters) {
  tryCatch({// contains letters * 3
            []() { mkn::kul::String::UINT16("a2c"); }, []() { mkn::kul::String::UINT16("1bc"); },
            []() { mkn::kul::String::UINT16("ab3"); }},
           true);
}

TEST(StringOperations, String_2_UInt16_t_valid) {
  tryCatch(
      {// valid
       []() { mkn::kul::String::UINT16("100"); }},
      false);
}

TEST(StringOperations, String_2_Int16_t_invalid_tooLarge) {
  tryCatch(
      {// toolarge
       []() {
         mkn::kul::String::INT16(std::to_string((std::numeric_limits<int16_t>::max)() + 10));
       }},
      true);
}

TEST(StringOperations, String_2_Int16_t_invalid_tooNegative) {
  tryCatch(
      {// tooNegative
       []() {
         mkn::kul::String::INT16(std::to_string(((std::numeric_limits<int16_t>::max)() + 10) * -1));
       }},
      true);
}

TEST(StringOperations, String_2_Int16_t_invalid_hasLetters) {
  tryCatch({// contains letters * 3
            []() { mkn::kul::String::INT16("a2c"); }, []() { mkn::kul::String::INT16("1bc"); },
            []() { mkn::kul::String::INT16("ab3"); }},
           true);
}

TEST(StringOperations, String_2_Int16_t_valid) {
  tryCatch({// valid
            []() { mkn::kul::String::INT16("100"); }, []() { mkn::kul::String::INT16("-100"); }},
           false);
}

TEST(StringOperations, String_2_UInt32_t_invalid_tooLarge) {
  tryCatch(
      {// toolarge
       []() {
         uint64_t val = (std::numeric_limits<uint32_t>::max)();
         val += 10;
         mkn::kul::String::UINT32(std::to_string(val));
       }},
      true);
}

TEST(StringOperations, String_2_UInt32_t_invalid_tooNegative) {
  tryCatch(
      {// tooNegative
       []() { mkn::kul::String::UINT32(std::to_string(-1)); }},
      true);
}

TEST(StringOperations, String_2_UInt32_t_invalid_hasLetters) {
  tryCatch({// contains letters * 3
            []() { mkn::kul::String::UINT32("a2c"); }, []() { mkn::kul::String::UINT32("1bc"); },
            []() { mkn::kul::String::UINT32("ab3"); }},
           true);
}

TEST(StringOperations, String_2_UInt32_t_valid) {
  tryCatch(
      {// valid
       []() { mkn::kul::String::UINT32("100"); }},
      false);
}

TEST(StringOperations, String_2_Int32_t_invalid_tooLarge) {
  tryCatch(
      {// toolarge
       []() {
         int64_t val = (std::numeric_limits<int32_t>::max)();
         val += 10;
         mkn::kul::String::INT32(std::to_string(val));
       }},
      true);
}

TEST(StringOperations, String_2_Int32_t_invalid_tooNegative) {
  tryCatch(
      {// tooNegative
       []() {
         int64_t val = (std::numeric_limits<int32_t>::max)();
         val += 10;
         mkn::kul::String::INT32("-" + std::to_string(val));
       }},
      true);
}

TEST(StringOperations, String_2_Int32_t_invalid_hasLetters) {
  tryCatch({// contains letters * 3
            []() { mkn::kul::String::INT32("a2c"); }, []() { mkn::kul::String::INT32("1bc"); },
            []() { mkn::kul::String::INT32("ab3"); }},
           true);
}
TEST(StringOperations, String_2_Int32_t_valid) {
  tryCatch({// valid
            []() { mkn::kul::String::INT32("100"); }, []() { mkn::kul::String::INT32("-100"); }},
           false);
}

TEST(StringOperations, String_2_UInt64_t_invalid_tooLarge) {
  tryCatch(
      {// toolarge
       []() {
         uint64_t val = (std::numeric_limits<uint64_t>::max)();
         mkn::kul::String::UINT64(std::to_string(val) + "0");
       }},
      true);
}

TEST(StringOperations, String_2_UInt64_t_invalid_tooNegative) {
  tryCatch(
      {// tooNegative
       []() {
         uint64_t val = (std::numeric_limits<uint64_t>::max)();
         mkn::kul::String::UINT64("-" + std::to_string(val) + "0");
       }},
      true);
}

TEST(StringOperations, String_2_UInt64_t_invalid_hasLetters) {
  tryCatch({// contains letters * 3
            []() { mkn::kul::String::UINT64("a2c"); }, []() { mkn::kul::String::UINT64("1bc"); },
            []() { mkn::kul::String::UINT64("ab3"); }},
           true);
}

TEST(StringOperations, String_2_UInt64_t_valid) {
  tryCatch(
      {// valid
       []() { mkn::kul::String::UINT64(std::to_string((std::numeric_limits<uint64_t>::max)())); }},
      false);
}

TEST(StringOperations, String_2_Int64_t_invalid) {
  tryCatch({// toolarge
            []() {
              uint64_t val = (std::numeric_limits<uint64_t>::max)();
              mkn::kul::String::INT64(std::to_string(val) + "0");
            },
            // tooNegative
            []() { mkn::kul::String::INT64(std::to_string(-1)); },
            // contains letters * 3
            []() { mkn::kul::String::INT64("a2c"); }, []() { mkn::kul::String::INT64("1bc"); },
            []() { mkn::kul::String::INT64("ab3"); }},
           true);
}

TEST(StringOperations, String_2_Int64_t_valid) {
  tryCatch(
      {// valid
       []() { mkn::kul::String::INT64(std::to_string((std::numeric_limits<int64_t>::max)())); }},
      false);
}

#include <string_view>

namespace {
constexpr std::string_view sv_a = "ab", sv_b = "cd";
}

TEST(StringConvert, to_from) {
  EXPECT_EQ(mkn::kul::to_string(1.5), "1.5");
  EXPECT_EQ(mkn::kul::to_string_with_precision(1.25, 3), "1.250");
  EXPECT_EQ(mkn::kul::to_string_fixed_width(1.5, 2, 7), "0001.50");
  EXPECT_EQ(mkn::kul::from_string<int>("42"), 42);
  EXPECT_THROW((void)mkn::kul::from_string<int>("x"), std::runtime_error);
}

TEST(StringConvert, compile_time) {
  static_assert(mkn::kul::join_string_views_v<sv_a, sv_b> == "abcd");
  static_assert(mkn::kul::to_string_view_v<int, 0> == "0");
  static_assert(mkn::kul::to_string_view_v<int, 7> == "7");
  static_assert(mkn::kul::to_string_view_v<int, 10> == "10");
  static_assert(mkn::kul::to_string_view_v<int, -305> == "-305");
  static_assert(mkn::kul::to_string_view_v<unsigned, 1234u> == "1234");
  static_assert(mkn::kul::to_string_view_v<long, -9> == "-9");
}
