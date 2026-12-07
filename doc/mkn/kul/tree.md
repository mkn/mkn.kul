# `mkn/kul/tree.hpp` — Path Patterns

**Namespace:** `mkn::kul::fsys`

## class `Tree`

What a path pattern names under a root, walked a directory at a time and yielded as it is found
([Generator](generator.md)): nothing is collected. A level of the pattern being walked holds its
directory's matches, sorted, until it has walked them all, so a walk holds at most one list per
part of the pattern.

```cpp
struct TreeEntry {
  enum class Kind : std::uint8_t { file, dir };
  Kind kind;                              // what the path resolves to, symlinks followed
  std::filesystem::path path;             // as the pattern writes it: relative to the root if it is
  std::filesystem::directory_entry entry; // queried only when asked
};

class Tree {
 public:
  explicit Tree(std::string_view pattern,
                std::filesystem::path root = std::filesystem::current_path());
  Generator<TreeEntry> walk() const&;   // the tree must outlive the walk
  Generator<TreeEntry> walk() &&;       // a temporary tree is moved into the walk
  Generator<TreeEntry> walk() const&&;  // a const temporary is copied into it
};
```

The pattern's parts, split on `/`, are one directory level each:

- a part without `( )` is a name: it matches itself, if it exists;
- a part with `( )` is a regex (ECMAScript) matching a whole name at its level, so it can't hold a
  `/`.

Every part but the last names directories; the last names files and directories, each yielded with
its kind. Nothing below the pattern's depth is matched: depth is written, one part a level. Each
directory's matches are yielded sorted. An absolute pattern (`/x`, `C:/x`) ignores the root; `.`
parts are dropped.

Symlinks are followed: a link to a directory is walked into, and `kind` is its target's. Whether an
entry is itself a link, or anything else about it, is the caller's question, asked of `entry` when
wanted (`entry.is_symlink()`, `entry.file_size()`, ...): the walk queries nothing more than `kind`
needs, and what a directory listing reports comes cached on most systems.

A path that doesn't exist, or a file where the pattern names a directory, matches nothing. A
directory that can't be read (permissions, I/O) throws `std::filesystem::filesystem_error` from the
walk, so an empty walk always means nothing matched.

```cpp
// tst/a/test_x.cpp tst/a/other.cpp tst/b/test_y.cpp tst/b/deep/test_z.cpp
for (auto const& e : mkn::kul::fsys::Tree{"tst/(\\w+)/test_(\\w+).cpp"}.walk())
  if (e.kind == mkn::kul::fsys::TreeEntry::Kind::file) std::cout << e.path << "\n";
// tst/a/test_x.cpp
// tst/b/test_y.cpp
```

| pattern | yields |
|---|---|
| `tst/a/test_x.cpp` | the file, if it exists |
| `tst/(\w+)` | `tst/a`, `tst/b` (directories) |
| `tst/b/(.*)` | `tst/b/deep` (a directory), `tst/b/test_y.cpp` |
| `tst/(.*)/(.*)/(.*)` | `tst/b/deep/test_z.cpp` |
