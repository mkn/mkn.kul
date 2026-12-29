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
#ifndef MKN_KUL_DAO_ONE_OF_HPP_
#define MKN_KUL_DAO_ONE_OF_HPP_

// an option with modes: a DAO per mode, in the order of the mode enum's dao::names; mode is the
//  active one's. Others may be held too, so the active mode can change at run time. Read (YAML)
//  as a map: "mode", one of the names, and the active mode's DAO's fields beside it

#include "mkn/kul/dao.hpp"
#include "mkn/kul/except.hpp"
#include "mkn/kul/lang/cpp/compiler/def.hpp"

#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

namespace mkn::kul::dao {

template <typename Mode>
concept NamedMode = std::is_enum_v<Mode> and requires { names<Mode>::of; };

template <NamedMode Mode, typename... Daos>
  requires(sizeof...(Daos) > 0)
struct OneOf {
  using mode_type = Mode;
  static constexpr std::size_t size = sizeof...(Daos);
  static_assert(std::size(names<Mode>::of) == size, "OneOf: a DAO per name of Mode");

  template <Mode m>
  using Dao_t = std::tuple_element_t<static_cast<std::size_t>(m), std::tuple<Daos...>>;

  Mode mode{};
  std::tuple<std::optional<Daos>...> specs{};

  // m active, its DAO dao
  template <Mode m>
  static OneOf of(Dao_t<m> dao = {}) {
    OneOf one;
    one.template set<m>(std::move(dao));
    return one;
  }

  template <Mode m>
  OneOf& set(Dao_t<m> dao = {}) {
    std::get<index_(m)>(specs) = std::move(dao);
    mode = m;
    return *this;
  }

  // the active mode by name: one of Mode's names, else throws naming them
  OneOf& select(std::string_view const name) {
    Mode m{};
    parse(std::string{name}, m, "OneOf");
    mode = m;
    return *this;
  }

  static constexpr std::string_view name_of(Mode const m) { return names<Mode>::of[index_(m)]; }
  MKN_KUL_FN_SIG_RET std::string_view name() const { return name_of(mode); }

  template <Mode m>
  MKN_KUL_FN_SIG_RET bool holds() const {
    return std::get<index_(m)>(specs).has_value();
  }

  // m's DAO, throws if none is held
  template <Mode m>
  auto& get() {
    return get_<m>(*this);
  }
  template <Mode m>
  auto& get() const {
    return get_<m>(*this);
  }

  // fn(the active mode's DAO): a table of a function per mode, indexed by mode
  decltype(auto) operator()(auto&& fn) {
    return visit_(*this, fn, std::make_index_sequence<size>{});
  }
  decltype(auto) operator()(auto&& fn) const {
    return visit_(*this, fn, std::make_index_sequence<size>{});
  }

 private:
  template <Mode m, typename Self>
  static auto& get_(Self& self) {
    auto& held = std::get<index_(m)>(self.specs);
    if (!held) KEXCEPT(Exception, "OneOf: no spec for mode " + std::string{name_of(m)});
    return *held;
  }

  static constexpr std::size_t index_(Mode const m) { return static_cast<std::size_t>(m); }

  template <typename Self, typename Fn, std::size_t... I>
  static decltype(auto) visit_(Self& self, Fn& fn, std::index_sequence<I...>) {
    using R = std::invoke_result_t<Fn&, decltype(*std::get<0>(self.specs))>;
    static_assert(
        (std::is_same_v<R, std::invoke_result_t<Fn&, decltype(*std::get<I>(self.specs))>> and ...),
        "OneOf: fn returns one type for every mode");
    using Fn_t = R (*)(Self&, Fn&);
    static constexpr std::array<Fn_t, size> table{
        +[](Self& s, Fn& f) -> R { return f(s.template get<static_cast<Mode>(I)>()); }...};
    auto const i = index_(self.mode);
    if (i >= size) KEXCEPT(Exception, "OneOf: mode out of range");
    return table[i](self, fn);
  }
};

template <typename T>
inline constexpr bool is_one_of = false;
template <typename Mode, typename... Daos>
inline constexpr bool is_one_of<OneOf<Mode, Daos...>> = true;

}  // namespace mkn::kul::dao

#endif  // MKN_KUL_DAO_ONE_OF_HPP_
