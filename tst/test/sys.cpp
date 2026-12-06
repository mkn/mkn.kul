#include "test_common.hpp"

#include "mkn/kul/io.hpp"
#include "mkn/kul/os.hpp"
#include "mkn/kul/sys.hpp"

// callers catch sys::Exception for load failures, e.g. to skip libraries that can't be loaded
TEST(SharedLibrary, MissingFileThrowsSysException) {
  EXPECT_THROW(mkn::kul::sys::SharedLibrary{"does_not_exist.so"}, mkn::kul::sys::Exception);
}

TEST(SharedLibrary, InvalidLibraryThrowsSysException) {
  mkn::kul::File const f{"not_a_library_kul_sys_test.so"};
  mkn::kul::io::Writer(f.full()) << "not an ELF/PE file";
  EXPECT_THROW(mkn::kul::sys::SharedLibrary{f.full()}, mkn::kul::sys::Exception);
  f.rm();
}

#if defined(__linux__)
// a bare name goes to the loader's search: libm's soname, not a file in the working directory
TEST(SharedLibrary, SonameLoadsThroughTheLoader) {
  mkn::kul::sys::SharedLibrary const lib{"libm.so.6"};
  auto* const cos = lib.function<double(double)>("cos");
  ASSERT_NE(cos, nullptr);
  EXPECT_EQ(cos(0.), 1.);
  EXPECT_EQ(lib.function<void()>("no_such_symbol_kul_sys_test"), nullptr);
}
#endif
