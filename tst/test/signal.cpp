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

#include "mkn/kul/signal.hpp"

#include "gtest/gtest.h"

#if !defined(_WIN32)

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <unistd.h>

namespace {

// the default action of SIGALRM ends it, if the handler returns to the crash forever
void crash_at(std::uintptr_t const address) {
  alarm(10);
  mkn::kul::Signal sig;
  sig.segv([](int) { std::fputs("segv callback\n", stderr); });
  sig.quiet();
  int volatile* volatile p = reinterpret_cast<int volatile*>(address);
  *p = 1;
}

TEST(SignalDeathTest, crashAtNull) {
  EXPECT_EXIT(crash_at(0), ::testing::ExitedWithCode(SIGSEGV), "segv callback");
}

// si_pid of a crash is part of its address, not a process
TEST(SignalDeathTest, crashNotAtNull) {
  EXPECT_EXIT(crash_at(8), ::testing::ExitedWithCode(SIGSEGV), "segv callback");
}

}  // namespace

#endif  // !_WIN32
