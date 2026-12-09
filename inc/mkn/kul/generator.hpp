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
#ifndef MKN_KUL_GENERATOR_HPP_
#define MKN_KUL_GENERATOR_HPP_

// Generator<T>: a coroutine yielding values of T one at a time, a single pass input range; no
//  values are kept, each lives in the coroutine until the next is asked for. std::generator's
//  role (C++23) for C++20; its own header: coroutines are host code only

#include <coroutine>
#include <cstddef>
#include <exception>
#include <iterator>
#include <memory>  // IWYU pragma: keep: std::addressof's standard header
#include <ranges>
#include <utility>

namespace mkn::kul {

template <typename T>
class Generator : public std::ranges::view_interface<Generator<T>> {
 public:
  struct promise_type;

  using Handle_t = std::coroutine_handle<promise_type>;

  struct promise_type {
    T const* value = nullptr;  // the yielded value, alive in the coroutine until it resumes
    std::exception_ptr error;

    Generator get_return_object() noexcept { return Generator{Handle_t::from_promise(*this)}; }
    // nothing runs until begin()
    std::suspend_always initial_suspend() const noexcept { return {}; }
    std::suspend_always final_suspend() const noexcept { return {}; }
    std::suspend_always yield_value(T const& v) noexcept {
      value = std::addressof(v);
      return {};
    }
    void return_void() const noexcept {}
    void unhandled_exception() noexcept { error = std::current_exception(); }
  };

  class iterator {
   public:
    using iterator_concept = std::input_iterator_tag;
    using value_type = T;
    using difference_type = std::ptrdiff_t;

    iterator() = default;
    explicit iterator(Handle_t const h) noexcept : h_{h} {}

    T const& operator*() const noexcept { return *h_.promise().value; }
    T const* operator->() const noexcept { return h_.promise().value; }
    iterator& operator++() {
      resume(h_);
      return *this;
    }
    void operator++(int) { ++*this; }
    friend bool operator==(iterator const& i, std::default_sentinel_t) noexcept {
      return !i.h_ || i.h_.done();
    }

   private:
    Handle_t h_;
  };

  Generator() = default;
  Generator(Generator&& that) noexcept : h_{std::exchange(that.h_, {})} {}
  Generator& operator=(Generator&& that) noexcept {
    if (this != &that) {
      if (h_) h_.destroy();
      h_ = std::exchange(that.h_, {});
    }
    return *this;
  }
  Generator(Generator const&) = delete;
  Generator& operator=(Generator const&) = delete;
  ~Generator() {
    if (h_) h_.destroy();
  }

  // runs to the first value: once, a generator is one pass
  iterator begin() {
    if (h_) resume(h_);
    return iterator{h_};
  }
  std::default_sentinel_t end() const noexcept { return {}; }

 private:
  explicit Generator(Handle_t const h) noexcept : h_{h} {}

  static void resume(Handle_t const h) {
    h.resume();
    if (auto const error = std::exchange(h.promise().error, {})) std::rethrow_exception(error);
  }

  Handle_t h_;
};

}  // namespace mkn::kul

#endif /* MKN_KUL_GENERATOR_HPP_ */
