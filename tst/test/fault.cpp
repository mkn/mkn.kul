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

#include "mkn/kul/fault.hpp"
#include "mkn/kul/signal.hpp"

#include "gtest/gtest.h"

#if !defined(_WIN32)

#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <iostream>

namespace {

using mkn::kul::fault::Access;
using mkn::kul::fault::Fault;

std::size_t page() { return static_cast<std::size_t>(sysconf(_SC_PAGESIZE)); }

// where decode knows the registers
#if (defined(__linux__) || defined(__APPLE__)) && \
    (defined(__x86_64__) || defined(__i386__) || defined(__aarch64__))
#define READ "read"
#define WRITE "write"
#define EXECUTE "execute"
#define PC " pc=1"
#else
#define READ "access"
#define WRITE "access"
#define EXECUTE "access"
#define PC " pc=0"
#endif

int volatile* map(int const protection) {
  auto* const p = mmap(nullptr, page(), protection, MAP_PRIVATE | MAP_ANON, -1, 0);
  return p == MAP_FAILED ? nullptr : static_cast<int volatile*>(p);
}

int volatile* ours = nullptr;
// volatile: changed by the handler, in the middle of an access
int volatile served = 0;
Access volatile last = Access::unknown;
bool volatile blocked = false;

bool open_ours(Fault const& f) {
  if (f.address != ours) return false;
  last = f.access;
  served = served + 1;
  sigset_t now;
  pthread_sigmask(SIG_SETMASK, nullptr, &now);
  blocked = sigismember(&now, SIGUSR1) == 1;
  errno = EDOM;
  return mprotect(f.address, page(), PROT_READ | PROT_WRITE) == 0;
}

// an unmapped page, a SIGSEGV on every platform (macOS has SIGBUS for protected ones)
int volatile* unmapped() {
  auto* const p = map(PROT_READ);
  munmap(const_cast<int*>(p), page());
  return p;
}

void on_crash(int, siginfo_t* const info, void* const context) {
  auto const f = mkn::kul::fault::decode(*info, context);
  std::cerr << to_string(f.access) << " crash=" << f.crash << " address=" << (f.address == ours)
            << " pc=" << (f.pc != nullptr) << std::endl;
  std::_Exit(3);
}

void decoding() {
  alarm(10);
  struct sigaction sa{};
  sa.sa_sigaction = &on_crash;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, nullptr);
  ours = unmapped();
}

TEST(FaultDeathTest, decodesARead) {
  EXPECT_EXIT((decoding(), (void)*ours), ::testing::ExitedWithCode(3),
              READ " crash=1 address=1" PC);
}

TEST(FaultDeathTest, decodesAWrite) {
  EXPECT_EXIT(
      {
        decoding();
        *ours = 1;
      },
      ::testing::ExitedWithCode(3), WRITE " crash=1 address=1" PC);
}

TEST(FaultDeathTest, decodesRunningData) {
  EXPECT_EXIT((decoding(), reinterpret_cast<void (*)()>(reinterpret_cast<std::uintptr_t>(ours))()),
              ::testing::ExitedWithCode(3), EXECUTE " crash=1 address=1");
}

TEST(FaultDeathTest, aSentSignalIsNoCrash) {
  EXPECT_EXIT((decoding(), raise(SIGSEGV)), ::testing::ExitedWithCode(3), "access crash=0");
}

#if defined(__linux__)

void serving() {
  alarm(10);
  mkn::kul::fault::serve(&open_ours);
  ours = map(PROT_NONE);
}

void expect_served() {
  errno = E2BIG;
  *ours = 1;
  bool const kept = errno == E2BIG;
  int const value = *ours;
  std::cerr << "served " << served << " " << to_string(last) << " value " << value
            << " usr1 blocked " << blocked << " errno kept " << kept << std::endl;
}

TEST(FaultDeathTest, servedAccessesRunAgain) {
  EXPECT_EXIT((serving(), expect_served(), std::_Exit(0)), ::testing::ExitedWithCode(0),
              "served 1 " WRITE " value 1 usr1 blocked 1 errno kept 1");
}

TEST(FaultDeathTest, signalLeavesServedAccessesAlone) {
  EXPECT_EXIT(
      {
        serving();
        mkn::kul::Signal sig;  // its handler replaces fault's
        sig.quiet();
        expect_served();
        std::_Exit(0);
      },
      ::testing::ExitedWithCode(0), "served 1 " WRITE " value 1 usr1 blocked 1 errno kept 1");
}

TEST(FaultDeathTest, othersGoToThePreviousHandler) {
  EXPECT_EXIT(
      {
        decoding();
        serving();
        int volatile* volatile elsewhere = reinterpret_cast<int volatile*>(8);
        *elsewhere = 1;
      },
      ::testing::ExitedWithCode(3), WRITE " crash=1 address=0");
}

TEST(FaultDeathTest, aOneShotHandlerRunsOnce) {
  EXPECT_EXIT(
      {
        alarm(10);
        struct sigaction sa{};
        sa.sa_handler = [](int) { std::fputs("once\n", stderr); };
        sa.sa_flags = SA_RESETHAND;
        sigaction(SIGSEGV, &sa, nullptr);
        mkn::kul::fault::serve(&open_ours);
        raise(SIGSEGV);
        raise(SIGSEGV);
        std::_Exit(0);
      },
      ::testing::KilledBySignal(SIGSEGV), "^once\n$");
}

#endif  // __linux__

TEST(FaultDeathTest, othersEndTheProcessWithoutOne) {
  EXPECT_EXIT(
      {
        alarm(10);
        signal(SIGSEGV, SIG_DFL);
        mkn::kul::fault::serve(&open_ours);
        *unmapped() = 1;
      },
      ::testing::KilledBySignal(SIGSEGV), "");
}

TEST(FaultDeathTest, aSentSignalStaysIgnoredWithSigInfo) {
  EXPECT_EXIT(
      {
        alarm(10);
        struct sigaction sa{};
        sa.sa_handler = SIG_IGN;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, nullptr);
        mkn::kul::fault::serve(&open_ours);
        raise(SIGSEGV);
        std::_Exit(0);
      },
      ::testing::ExitedWithCode(0), "");
}

TEST(FaultDeathTest, aSentSignalStaysIgnored) {
  EXPECT_EXIT(
      {
        alarm(10);
        signal(SIGSEGV, SIG_IGN);
        mkn::kul::fault::serve(&open_ours);
        raise(SIGSEGV);
        std::_Exit(0);
      },
      ::testing::ExitedWithCode(0), "");
}

}  // namespace

#endif  // !_WIN32
