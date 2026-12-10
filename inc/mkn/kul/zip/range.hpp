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
#ifndef MKN_KUL_ZIP_RANGE_HPP_
#define MKN_KUL_ZIP_RANGE_HPP_

#include "mkn/kul/for.hpp"

#include <tuple>
#include <cstddef>
#include <utility>

namespace mkn::kul {

// zip_range(containers...): range-for over the containers' elements together, a tuple of
//  references a step, as many steps as the first container has elements

template <typename... Args>
struct Zipit {
  auto operator*() {
    return for_N_fold<sizeof...(Args)>([&](auto... ics) {
      return std::forward_as_tuple(std::get<decltype(ics)::value>(args)[idx]...);
    });
  }
  bool operator==(Zipit const& that) const { return idx == that.idx; }
  bool operator!=(Zipit const& that) const { return !(*(this) == that); }
  auto& operator++() {
    ++idx;
    return *this;
  }

  std::size_t idx = 0;
  std::tuple<Args...>& args;
};

template <typename... Args>
struct Zipper {
  using Iter = Zipit<Args...>;

  auto begin() { return Iter{0, tup}; }
  auto end() { return Iter{std::get<0>(tup).size(), tup}; }

  std::tuple<Args...> tup;
};

template <typename... Args>
auto zip_range(Args&&... args) {
  return Zipper<Args...>{std::forward_as_tuple(args...)};
}

}  // namespace mkn::kul

#endif /* MKN_KUL_ZIP_RANGE_HPP_ */
