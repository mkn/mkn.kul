/**
Copyright (c) 2026, Philip Deegan.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

    * Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above
copyright notice, this list of conditions and the following disclaimer
in the documentation and/or other materials provided with the
distribution.
    * Neither the name of Philip Deegan nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/
#ifndef MKN_KUL_TREE_HPP_
#define MKN_KUL_TREE_HPP_

// Tree: what a path pattern names under a root, walked a directory at a time and yielded as found
//  (Generator: a sorted list of matches per pattern level being walked, nothing else kept); see
//  doc/mkn/kul/tree.md

#include "mkn/kul/generator.hpp"
#include "mkn/kul/limits.hpp"

#include <algorithm>
#include <cctype>  // IWYU pragma: keep: std::isalpha, on Windows
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <coroutine>
#include <compare>

namespace mkn::kul::fsys {

struct TreeEntry {
  enum class Kind : std::uint8_t { file, dir };

  Kind kind;                   // what the path resolves to, symlinks followed
  std::filesystem::path path;  // as the pattern writes it: relative to the root if it is
  // the filesystem's own view, queried only when asked: entry.is_symlink(), entry.file_size() ...
  //  (what a directory listing reports comes cached on most systems)
  std::filesystem::directory_entry entry;
};

class Tree {
 public:
  // parts split on '/': one without ( ) a name, one with ( ) a regex matching a whole name
  explicit Tree(std::string_view pattern,
                std::filesystem::path root = std::filesystem::current_path())
      : root_{std::move(root)} {
    auto const start = absolute_start(pattern);
    start_ = std::filesystem::path{std::string{start}};
    pattern.remove_prefix(start.size());
    for (std::size_t from = 0; from <= pattern.size();) {
      auto const to = min_of(pattern.find('/', from), pattern.size());
      auto const part = pattern.substr(from, to - from);
      from = to + 1;
      if (part.empty() || part == ".") continue;
      auto const regex =
          part.find('(') != std::string_view::npos && part.find(')') != std::string_view::npos;
      parts_.push_back(
          {std::string{part},
           regex ? std::optional<std::regex>{std::regex{std::string{part}}} : std::nullopt});
    }
  }

  // every match, each directory's sorted: all parts but the last name directories, the last files
  //  and directories; nothing below the pattern's depth. What doesn't exist matches nothing, a
  //  directory that can't be read throws std::filesystem::filesystem_error from the walk. A named
  //  tree is walked in place (it must outlive the walk), a temporary one is moved (a const one
  //  copied) into it: for (auto& e : Tree{"x/(.*)"}.walk())
  [[nodiscard]] Generator<TreeEntry> walk() const& { return walk_(start_, 0); }
  [[nodiscard]] Generator<TreeEntry> walk() && { return owned(std::move(*this)); }
  [[nodiscard]] Generator<TreeEntry> walk() const&& { return owned(*this); }

 private:
  // absolute in the pattern's own '/' syntax: "/", or on Windows a drive "C:/"; else empty. Not
  //  root_path(): on Windows it takes the backslash of a regex like \d+(x) for a separator
  static std::string_view absolute_start(std::string_view const pattern) {
#if defined(_WIN32)
    if (pattern.size() > 2 && std::isalpha(static_cast<unsigned char>(pattern[0])) &&
        pattern[1] == ':' && pattern[2] == '/')
      return pattern.substr(0, 3);
#endif
    return pattern.starts_with('/') ? pattern.substr(0, 1) : std::string_view{};
  }

  struct Part {
    std::string name;
    std::optional<std::regex> regex;
  };

  [[nodiscard]] static Generator<TreeEntry> owned(Tree const self) {
    for (auto const& entry : self.walk_(self.start_, 0)) co_yield entry;
  }
  [[nodiscard]] Generator<TreeEntry> walk_(std::filesystem::path const dir,
                                           std::size_t const i) const;

  // a path that doesn't exist, or a file where a directory was named, matches nothing; any other
  //  error is the walk's
  void check(std::error_code const& ec, std::filesystem::path const& path) const {
    if (ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory)
      throw std::filesystem::filesystem_error{"Tree::walk", root_ / path, ec};
  }

  std::filesystem::path root_, start_;
  std::vector<Part> parts_;
};

inline Generator<TreeEntry> Tree::walk_(std::filesystem::path const dir,
                                        std::size_t const i) const {
  if (i == parts_.size()) co_return;
  auto const& part = parts_[i];
  auto const last = i + 1 == parts_.size();

  // this directory's matches, held while this level is walked: a listing's entries as listed
  std::vector<std::pair<std::string, std::filesystem::directory_entry>> matches;
  if (!part.regex)
    matches.emplace_back(part.name, std::filesystem::directory_entry{});
  else {
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator{root_ / dir, ec};
         !ec && it != std::filesystem::directory_iterator{}; it.increment(ec)) {
      auto name = it->path().filename().string();
      if (std::regex_match(name, *part.regex)) matches.emplace_back(std::move(name), *it);
    }
    check(ec, dir);
    std::sort(matches.begin(), matches.end(),
              [](auto const& a, auto const& b) { return a.first < b.first; });
  }

  for (auto& [name, entry] : matches) {
    auto const path = dir / name;
    std::error_code ec;
    if (!part.regex)
      entry = std::filesystem::directory_entry{root_ / path, ec};  // a name: looked up
    check(ec, path);
    auto const status = entry.status(ec);  // links followed: what the entry is
    check(ec, path);
    if (std::filesystem::is_directory(status)) {
      if (last)
        co_yield TreeEntry{TreeEntry::Kind::dir, path, std::move(entry)};
      else
        for (auto const& child : walk_(path, i + 1)) co_yield child;
    } else if (last && std::filesystem::exists(status))
      co_yield TreeEntry{TreeEntry::Kind::file, path, std::move(entry)};
  }
}

}  // namespace mkn::kul::fsys

#endif /* MKN_KUL_TREE_HPP_ */
