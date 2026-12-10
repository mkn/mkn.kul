#include "test_common.hpp"

#include "mkn/kul/tree.hpp"

#include <filesystem>
#include <system_error>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

// root/a/test_x.cpp a/other.cpp b/test_y.cpp b/deep/test_z.cpp top.cpp
class TreeTest : public ::testing::Test {
 protected:
  void SetUp() override {
    root = fs::temp_directory_path() / ("mkn_kul_tree_" + std::to_string(std::random_device{}()));
    for (auto const* file :
         {"a/test_x.cpp", "a/other.cpp", "b/test_y.cpp", "b/deep/test_z.cpp", "top.cpp"}) {
      fs::create_directories((root / file).parent_path());
      std::ofstream{root / file} << "\n";
    }
  }
  void TearDown() override {
    std::error_code ec;
    fs::permissions(root / "locked", fs::perms::owner_all, ec);  // to remove it
    fs::remove_all(root);
  }

  // each match as "f path" or "d path", in the order yielded
  [[nodiscard]] std::vector<std::string> walk(std::string const& pattern) const {
    std::vector<std::string> seen;
    for (auto const& entry : mkn::kul::fsys::Tree{pattern, root}.walk())
      seen.push_back((entry.kind == mkn::kul::fsys::TreeEntry::Kind::file ? "f " : "d ") +
                     entry.path.generic_string());
    return seen;
  }

  fs::path root;
};

using V = std::vector<std::string>;

}  // namespace

TEST_F(TreeTest, aNameIsItselfIfItExists) {
  EXPECT_EQ(walk("a/test_x.cpp"), (V{"f a/test_x.cpp"}));
  EXPECT_EQ(walk("./b/deep"), (V{"d b/deep"}));
  EXPECT_EQ(walk("a/missing.cpp"), V{});
  EXPECT_EQ(walk("top.cpp/x"), V{});  // a file is not a directory
}

TEST_F(TreeTest, aRegexPartMatchesAWholeNameAtItsLevel) {
  EXPECT_EQ(walk("(\\w+)/test_(\\w+).cpp"), (V{"f a/test_x.cpp", "f b/test_y.cpp"}));
  EXPECT_EQ(walk("(a)/(.*)"), (V{"f a/other.cpp", "f a/test_x.cpp"}));
  EXPECT_EQ(walk("b/(test_\\w+).cpp"), (V{"f b/test_y.cpp"}));
  EXPECT_EQ(walk("(t)"), V{});  // a whole name, not a part of one
}

TEST_F(TreeTest, theLastPartNamesFilesAndDirectories) {
  EXPECT_EQ(walk("(.*)"), (V{"d a", "d b", "f top.cpp"}));
  EXPECT_EQ(walk("b/(.*)"), (V{"d b/deep", "f b/test_y.cpp"}));
}

TEST_F(TreeTest, depthIsWritten) {
  EXPECT_EQ(walk("b/(test_\\w+).cpp"), (V{"f b/test_y.cpp"}));
  EXPECT_EQ(walk("b/(\\w+)/(test_\\w+).cpp"), (V{"f b/deep/test_z.cpp"}));
  EXPECT_EQ(walk("(.*)/(.*)/(.*)"), (V{"f b/deep/test_z.cpp"}));
}

TEST_F(TreeTest, aLeadingBackslashIsARegexNotARoot) {  // Windows' root_path() takes it for one
  EXPECT_EQ(walk("\\w+(.cpp)"), (V{"f top.cpp"}));
  EXPECT_EQ(walk("\\w+(.cpp)"), walk("(\\w+.cpp)"));
}

TEST_F(TreeTest, anAbsolutePatternIgnoresTheRoot) {
  auto const abs = (root / "a").generic_string() + "/(test_\\w+).cpp";
  auto const seen = walk(abs);
  ASSERT_EQ(seen.size(), 1u);
  EXPECT_EQ(seen[0], "f " + (root / "a" / "test_x.cpp").generic_string());
}

TEST_F(TreeTest, aNamedTreeWalksInPlaceAndAgain) {
  mkn::kul::fsys::Tree const tree{"(\\w+)/test_(\\w+).cpp", root};
  for (int pass = 0; pass < 2; ++pass) {  // each walk() a fresh pass
    std::vector<std::string> seen;
    for (auto const& entry : tree.walk()) seen.push_back(entry.path.generic_string());
    EXPECT_EQ(seen, (V{"a/test_x.cpp", "b/test_y.cpp"}));
  }
}

TEST_F(TreeTest, aConstTemporaryIsCopiedIntoTheWalk) {
  auto const make = [&]() -> mkn::kul::fsys::Tree const {
    return mkn::kul::fsys::Tree{"b/(.*)", root};
  };
  auto walk = make().walk();  // the tree is gone: the walk holds its own
  std::vector<std::string> seen;
  for (auto const& entry : walk) seen.push_back(entry.path.generic_string());
  EXPECT_EQ(seen, (V{"b/deep", "b/test_y.cpp"}));
}

TEST_F(TreeTest, anUnreadableDirectoryThrows) {
  fs::create_directories(root / "locked" / "x");
  fs::permissions(root / "locked", fs::perms::none);
  std::error_code ec;
  if (fs::directory_iterator{root / "locked", ec}; !ec)
    GTEST_SKIP() << "the directory is readable anyway (root, or no POSIX permissions)";
  EXPECT_THROW((void)walk("locked/(.*)"), fs::filesystem_error);
  EXPECT_EQ(walk("(a)/(.*)"), (V{"f a/other.cpp", "f a/test_x.cpp"}));  // not listed: no error
}

TEST_F(TreeTest, aSymlinkIsFollowedAndKnownOnAsking) {
  std::error_code ec;
  fs::create_directory_symlink(root / "a", root / "c", ec);
  if (!ec) fs::create_symlink(root / "top.cpp", root / "l.cpp", ec);
  if (ec) GTEST_SKIP() << "no symlinks here: " << ec.message();
  std::vector<std::string> seen;
  for (auto const& e : mkn::kul::fsys::Tree{"(.*)", root}.walk())
    seen.push_back((e.entry.is_symlink() ? "link " : "") + e.path.generic_string() +
                   (e.kind == mkn::kul::fsys::TreeEntry::Kind::dir ? "/" : ""));
  EXPECT_EQ(seen, (V{"a/", "b/", "link c/", "link l.cpp", "top.cpp"}));
  EXPECT_EQ(walk("c/(test_\\w+).cpp"), (V{"f c/test_x.cpp"}));  // through a linked directory
  EXPECT_EQ(walk("c"), (V{"d c"}));                             // a name, looked up
}
