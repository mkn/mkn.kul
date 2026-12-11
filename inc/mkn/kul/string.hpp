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
#ifndef MKN_KUL_STRING_HPP_
#define MKN_KUL_STRING_HPP_

#include "mkn/kul/except.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <cctype>
#include <cerrno>
#include <string>
#include <type_traits>
#include <string_view>
#include <stdexcept>
#include <cstddef>
#include <iomanip>
#include <array>
#include <vector>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <sstream>
#include <utility>
#include <algorithm>
#include <unordered_map>

namespace mkn {
namespace kul {

enum STR_INT_RET { IS_SUCCESS = 0, IS_OVERFLOW, IS_UNDERFLOW, IS_INCONVERTIBLE };

struct Between {
  std::string remaining;
  std::optional<std::string> found;
  bool error = 0;
};

class StringException : public mkn::kul::Exception {
 public:
  StringException(char const* f, uint16_t const& l, std::string const& s)
      : mkn::kul::Exception(f, l, s) {}
};

class StringOpHelper {
  friend class String;

 private:
  std::unordered_map<uint16_t, std::string> STR_INT_STR;
  std::string getStrForRet(const STR_INT_RET& ret) { return (*STR_INT_STR.find(ret)).second; }
  StringOpHelper() {
    STR_INT_STR.insert(std::make_pair(0, "SUCCESS"));
    STR_INT_STR.insert(std::make_pair(1, "OVERFLOW"));
    STR_INT_STR.insert(std::make_pair(2, "UNDERFLOW"));
    STR_INT_STR.insert(std::make_pair(3, "INCONVERTIBLE"));
  }

 public:
  static StringOpHelper& INSTANCE() {
    static StringOpHelper i;
    return i;
  }
};

class String {
 public:
  static void REPLACE(std::string& s, std::string const& f, std::string const& r) {
    std::size_t p = 0;
    if ((p = s.find(f)) != std::string::npos) s.replace(p, f.size(), r);
  }
  static void REPLACE_ALL(std::string& s, std::string const& f, std::string const& r) {
    std::size_t p = s.find(f);
    while (p != std::string::npos) {
      s.replace(s.find(f, p), f.size(), r);
      p = s.find(f, p + r.size());
    }
  }
  static void TRIM_LEFT(std::string& s, char const& delim = ' ') {
    s.erase(0, s.find_first_not_of(delim));
  }
  static void TRIM_RIGHT(std::string& s, char const& delim = ' ') {
    while (!s.empty() && s.back() == delim) s.pop_back();
  }
  static void TRIM(std::string& s) {
    while (s.find(' ') == 0 || s.find('\t') == 0) s.erase(0, 1);
    if (s.size() == 0) return;
    while (s.rfind(' ') == s.size() - 1 || s.rfind('\t') == s.size() - 1) s.pop_back();
  }

  template <typename V>
  static void TRIM(V& strs) {
    for (auto& v : strs) TRIM(v);
  }

  static void PAD(std::string& s, uint16_t const& p) {
    while (s.size() < p) s += " ";
  }
  static std::vector<std::string> SPLIT(std::string const& s, char const& d) {
    std::vector<std::string> v;
    SPLIT(s, d, v);
    return v;
  }
  static void SPLIT(std::string const& s, char const& d, std::vector<std::string>& v) {
    if (s.find(d) != std::string::npos) {
      std::string l;
      std::stringstream stream(s);
      while (std::getline(stream, l, d))
        if (l.compare("") != 0) v.push_back(l);
    } else
      v.push_back(s);
  }
  static std::vector<std::string> SPLIT(std::string const& s, std::string const& d) {
    std::vector<std::string> v;
    SPLIT(s, d, v);
    return v;
  }
  static void SPLIT(std::string const& s, std::string const& d, std::vector<std::string>& v) {
    std::string l = s;
    std::size_t pos = 0;
    while ((pos = l.find(d)) != std::string::npos) {
      v.push_back(l.substr(0, pos));
      l = l.substr(pos + 1);
    }
    v.push_back(l);
  }
  static std::vector<std::string> ESC_SPLIT(std::string const& s, char const& d,
                                            char const& e = '\\') {
    std::vector<std::string> v;
    ESC_SPLIT(s, d, v, e);
    return v;
  }
  static void ESC_SPLIT(std::string const& s, char const& d, std::vector<std::string>& v,
                        char const& e = '\\') {
    std::string l = s, es = std::string(1, e);
    std::string tmp = l;
    std::size_t pos = 0, esc = 0;
    while ((pos = l.find(d, esc)) != std::string::npos) {
      if (pos && l[pos - 1] == e) {
        esc = pos + 1;
        tmp = l.substr(esc);
        continue;
      }
      if (tmp.find(d, esc) == std::string::npos) break;
      std::string t = l.substr(0, pos);
      REPLACE_ALL(t, es, "");
      v.push_back(t);
      l = l.substr(pos + 1);
      esc = 0;
      tmp = l;
    }
    REPLACE_ALL(l, es, "");
    v.push_back(l);
  }
  static bool NO_CASE_CMP(std::string a, std::string b) {
    std::transform(a.begin(), a.end(), a.begin(), ::tolower);
    std::transform(b.begin(), b.end(), b.begin(), ::tolower);
    return (a == b);
  }
  static Between BETWEEN(std::string const& in, std::string lstr, std::string rstr) {
    Between ret{in, {}, 0};

    auto lpos = in.find(lstr), rpos = in.rfind(rstr);

    if (lpos != std::string::npos) {
      if (rpos == std::string::npos) {
        ret.error = 1;
        return ret;
      }
      ret.found = in.substr(lpos + 1, rpos - lpos - 1);
      ret.remaining = in.substr(0, lpos) + in.substr(rpos + 1);
    }

    return ret;
  }

  static std::vector<std::string> LINES(std::string const& s) {
    std::vector<std::string> v;
    LINES(s, v);
    return v;
  }
  static void LINES(std::string const& s, std::vector<std::string>& v) {
    if (s.find("\n") != std::string::npos) {
      std::string l;
      std::stringstream ss(s);
      while (std::getline(ss, l))
        if (!l.empty()) v.push_back(l);
    } else
      v.push_back(s);
  }

  // the words of a value as written (a settings or project file's): whitespace separates,
  //  "..." / '...' group (literal inside, the quotes dropped), "\ " outside quotes is a space, any
  //  other backslash kept (C:\SDK\lib, a regex's \.). Not cli::asArgs, for command lines, where a
  //  backslash escapes
  static std::vector<std::string> WORDS(std::string const& s) KTHROW(StringException) {
    std::vector<std::string> out;
    std::string cur;
    char quote = 0;
    auto const push = [&]() {
      if (cur.size()) out.push_back(cur);
      cur.clear();
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
      char const c = s[i];
      if (quote) {
        if (c == quote)
          quote = 0;
        else
          cur += c;
      } else if (c == '\\' && i + 1 < s.size() && s[i + 1] == ' ')
        cur += s[++i];
      else if (c == '"' || c == '\'')
        quote = c;
      else if (std::isspace(static_cast<unsigned char>(c)))
        push();
      else
        cur += c;
    }
    if (quote) KEXCEPT(StringException, "Unclosed quote in: " + s);
    push();
    return out;
  }

  static bool BOOL(std::string s) {
    TRIM(s);
    std::vector<std::string> const& pos{"yes", "y", "true", "1"};
    std::vector<std::string> const& neg{"no", "n", "false", "0"};
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    if (std::find(pos.begin(), pos.end(), s) != pos.end()) return true;
    if (std::find(neg.begin(), neg.end(), s) != neg.end()) return false;
    KEXCEPT(StringException, "input not bool-able, " + s);
  }

  static uint16_t UINT16(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, uint32_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtoul(s, &end, 10);
      if ((errno == ERANGE) || lresult > UINT16_MAX) return IS_OVERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    uint32_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "UINT16 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    uint16_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "UINT16 conversion failed");
    return result;
  }
  static int16_t INT16(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, int32_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtol(s, &end, 10);
      if ((errno == ERANGE) || lresult > INT16_MAX) return IS_OVERFLOW;
      if ((errno == ERANGE) || lresult < INT16_MIN) return IS_UNDERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    int32_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "INT16 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    int16_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "INT16 conversion failed");
    return result;
  }

  static uint32_t UINT32(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, uint64_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtoull(s, &end, 10);
      if ((errno == ERANGE) || lresult > UINT32_MAX) return IS_OVERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    uint64_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "UINT32 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    uint32_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "UINT32 conversion failed");
    return result;
  }
  static int32_t INT32(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, int64_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtoll(s, &end, 10);
      if ((errno == ERANGE) || lresult > INT32_MAX) return IS_OVERFLOW;
      if ((errno == ERANGE) || lresult < INT32_MIN) return IS_UNDERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    int64_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "INT32 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    int32_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "INT32 conversion failed");
    return result;
  }

  static uint64_t UINT64(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, uint64_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtoull(s, &end, 10);
      if ((errno == ERANGE) || lresult > UINT64_MAX) return IS_OVERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    uint64_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "UINT64 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    uint64_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "UINT64 conversion failed");
    return result;
  }

  static int64_t INT64(std::string const& str) KTHROW(StringException) {
    auto lambda = [](char const* s, int64_t& lresult) {
      char* end;
      errno = 0;
      lresult = strtoll(s, &end, 10);
      if ((errno == ERANGE) || lresult > INT64_MAX) return IS_OVERFLOW;
      if ((errno == ERANGE) || lresult < 0) return IS_UNDERFLOW;
      if (*s == '\0' || *end != '\0') return IS_INCONVERTIBLE;
      return IS_SUCCESS;
    };
    int64_t lresult = 0;
    STR_INT_RET ret = lambda(str.c_str(), lresult);
    if (ret != IS_SUCCESS)
      KEXCEPT(StringException,
              "INT64 conversion failed, reason: " + StringOpHelper::INSTANCE().getStrForRet(ret));
    int64_t result = lresult;
    if (result != lresult) KEXCEPT(StringException, "INT64 conversion failed");
    return result;
  }
};
// v as operator<< writes it
inline auto to_string(auto const& v) {
  std::stringstream ss;
  ss << v;
  return ss.str();
}

// value in fixed notation with len decimals
template <typename T>
MKN_KUL_FN_SIG_RET std::string to_string_with_precision(T const& value, std::size_t const len) {
  std::ostringstream out;
  out.precision(len);
  out << std::fixed << value;
  return out.str();
}

// value in fixed notation with precision decimals, padded on the left with fill to width
template <typename T>
MKN_KUL_FN_SIG_RET auto to_string_fixed_width(T const& value, std::size_t const& precision,
                                              std::size_t const& width, char const& fill = '0') {
  std::ostringstream out;
  out.width(width);
  out.precision(precision);
  out << std::setfill(fill) << std::fixed << value;
  return out.str();
}

// T as operator>> reads it from s, throws if it can't
template <typename T>
MKN_KUL_FN_SIG_RET T from_string(std::string const& s) {
  T t;
  std::stringstream ss(s);
  ss >> t;
  if (ss.fail()) throw std::runtime_error("mkn::kul::from_string: cannot parse T from: " + s);
  return t;
}

// compile-time concatenation of string_views with static storage
template <std::string_view const&... Strs>
struct join_string_views {
  static constexpr auto impl() noexcept {
    constexpr std::size_t len = (Strs.size() + ... + 0);
    std::array<char, len + 1> arr{};
    auto append = [i = 0, &arr](auto const& s) mutable {
      for (auto c : s) arr[i++] = c;
    };
    (append(Strs), ...);
    arr[len] = 0;
    return arr;
  }
  static constexpr auto arr = impl();
  static constexpr std::string_view value{arr.data(), arr.size() - 1};
};

template <std::string_view const&... Strs>
static constexpr auto join_string_views_v = join_string_views<Strs...>::value;

// compile-time decimal string of the integer t
template <typename T, T t>
struct to_string_view {
  static constexpr std::size_t size() {
    std::size_t len = 1;
    if constexpr (std::is_signed_v<T>)
      if (t < 0) ++len;
    for (auto n = t / 10; n != 0; n /= 10) ++len;
    return len;
  }

  static constexpr auto impl() noexcept {
    std::array<char, size() + 1> arr{};
    auto i = size();
    auto n = t;
    do {
      auto d = n % 10;
      if constexpr (std::is_signed_v<T>)
        if (d < 0) d = -d;
      arr[--i] = "0123456789"[d];
      n /= 10;
    } while (n != 0);
    if constexpr (std::is_signed_v<T>)
      if (t < 0) arr[--i] = '-';
    return arr;
  }

  static constexpr auto arr = impl();
  static constexpr std::string_view value{arr.data(), arr.size() - 1};
};

template <typename T, T t>
static constexpr auto to_string_view_v = to_string_view<T, t>::value;

}  // namespace kul
}  // namespace mkn
#endif /* MKN_KUL_STRING_HPP_ */
