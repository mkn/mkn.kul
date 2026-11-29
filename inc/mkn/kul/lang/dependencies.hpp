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
#ifndef MKN_KUL_LANG_DEPENDENCIES_HPP
#define MKN_KUL_LANG_DEPENDENCIES_HPP

// the files a compile read, from the dependency file it wrote (Compiler::dependencyArgs)

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mkn::kul::lang::dependencies {

// a file's text, none if it cannot be read
inline std::optional<std::string> read(std::string const& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// make format (gcc / clang -MMD -MF, nvcc): the prerequisites of the first rule, its source first.
//  The target ends at the first ':' before whitespace (not C:\ / C:/). Backslashes before a space,
//  tab, '#' or line end come in a run, as gcc writes them: 2n+1 are n backslashes and that
//  character in the name, 2n are n backslashes and the character as it is (a separator, a line
//  continued by one more); "$$" is '$'; other backslashes are as they are (Windows separators)
inline std::vector<std::string> make(std::string_view const text) {
  std::vector<std::string> files;
  std::size_t i = 0;
  for (; i < text.size(); ++i)
    if (text[i] == ':' && (i + 1 == text.size() || text[i + 1] == ' ' || text[i + 1] == '\t' ||
                           text[i + 1] == '\n' || text[i + 1] == '\r'))
      break;
  std::string word;
  auto const end_word = [&] {
    if (!word.empty()) files.push_back(std::move(word));
    word.clear();
  };
  for (++i; i < text.size(); ++i) {
    char const c = text[i];
    if (c == '\\') {
      std::size_t run = 1;
      while (i + run < text.size() && text[i + run] == '\\') ++run;
      char const n = i + run < text.size() ? text[i + run] : '\0';
      bool const eol =
          n == '\n' || (n == '\r' && i + run + 1 < text.size() && text[i + run + 1] == '\n');
      if (n == ' ' || n == '\t' || n == '#' || eol) {
        word.append(run / 2, '\\');
        i += run - 1;                // at the last backslash
        if (run % 2 == 0) continue;  // the character as it is, next
        if (eol) {                   // continues
          end_word();
          i += n == '\n' ? 1 : 2;
        } else {
          word += n;
          ++i;
        }
        continue;
      }
      word.append(run, '\\');  // separators
      i += run - 1;
      continue;
    }
    if (c == '$' && i + 1 < text.size() && text[i + 1] == '$') {
      word += '$';
      ++i;
      continue;
    }
    if (c == '\n' || c == '\r') break;  // the rule's end
    if (c == ' ' || c == '\t')
      end_word();
    else
      word += c;
  }
  end_word();
  return files;
}

namespace detail {
// a JSON string at text[i] (the opening quote), i left after it; none if malformed
inline std::optional<std::string> json_string(std::string_view const text, std::size_t& i) {
  std::string out;
  auto const utf8 = [&](std::uint32_t const c) {
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  };
  auto const hex4 = [&](std::size_t const at) -> std::optional<std::uint32_t> {  // text[at, at + 4)
    if (at + 4 > text.size()) return std::nullopt;
    std::uint32_t v = 0;
    for (std::size_t k = at; k < at + 4; ++k) {
      char const h = text[k];
      v <<= 4;
      if (h >= '0' && h <= '9')
        v |= static_cast<std::uint32_t>(h - '0');
      else if (h >= 'a' && h <= 'f')
        v |= static_cast<std::uint32_t>(h - 'a' + 10);
      else if (h >= 'A' && h <= 'F')
        v |= static_cast<std::uint32_t>(h - 'A' + 10);
      else
        return std::nullopt;
    }
    return v;
  };
  for (++i; i < text.size(); ++i) {
    char const c = text[i];
    if (c == '"') {
      ++i;
      return out;
    }
    if (c != '\\') {
      out += c;
      continue;
    }
    if (++i == text.size()) return std::nullopt;
    switch (text[i]) {
      case 'n':
        out += '\n';
        break;
      case 't':
        out += '\t';
        break;
      case 'r':
        out += '\r';
        break;
      case 'b':
        out += '\b';
        break;
      case 'f':
        out += '\f';
        break;
      case 'u': {  // a UTF-16 unit; a high and a low surrogate are one character
        auto const u = hex4(i + 1);
        if (!u) return std::nullopt;
        i += 4;
        if (*u >= 0xD800 && *u < 0xDC00 && i + 2 < text.size() && text[i + 1] == '\\' &&
            text[i + 2] == 'u')
          if (auto const lo = hex4(i + 3); lo && *lo >= 0xDC00 && *lo < 0xE000) {
            utf8(0x10000 + ((*u - 0xD800) << 10) + (*lo - 0xDC00));
            i += 6;
            break;
          }
        utf8(*u);
        break;
      }
      default:
        out += text[i];  // \" \\ \/
    }
  }
  return std::nullopt;
}

// the strings of the array at key's first appearance, none if absent or malformed
inline std::optional<std::vector<std::string>> json_strings(std::string_view const text,
                                                            std::string_view const key) {
  auto at = text.find("\"" + std::string(key) + "\"");
  if (at == std::string_view::npos) return std::nullopt;
  at = text.find_first_not_of(" \t\r\n", at + key.size() + 2);
  if (at == std::string_view::npos || text[at] != ':') return std::nullopt;
  at = text.find_first_not_of(" \t\r\n", at + 1);
  std::vector<std::string> out;
  if (at == std::string_view::npos) return std::nullopt;
  if (text[at] == '"') {  // a string, not an array
    if (auto s = json_string(text, at)) return std::vector<std::string>{*s};
    return std::nullopt;
  }
  if (text[at] != '[') return std::nullopt;
  for (++at; at < text.size();) {
    at = text.find_first_not_of(" \t\r\n,", at);
    if (at == std::string_view::npos) return std::nullopt;
    if (text[at] == ']') return out;
    if (text[at] != '"') return std::nullopt;
    auto s = json_string(text, at);
    if (!s) return std::nullopt;
    out.push_back(std::move(*s));
  }
  return std::nullopt;
}
}  // namespace detail

// MSVC's /sourceDependencies JSON: its source, then its includes
inline std::vector<std::string> msvc(std::string_view const text) {
  std::vector<std::string> files;
  if (auto const s = detail::json_strings(text, "Source")) files = *s;
  if (auto const i = detail::json_strings(text, "Includes"))
    files.insert(files.end(), i->begin(), i->end());
  return files;
}

}  // namespace mkn::kul::lang::dependencies

#endif /* MKN_KUL_LANG_DEPENDENCIES_HPP */
