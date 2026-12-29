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
// IWYU pragma: private, include "mkn/kul/fault.hpp"
// IWYU pragma: friend ".*mkn/kul/os/(nix|nixish|bsd)/.*"

#ifndef MKN_KUL_OS_NIXISH_FAULT_HPP_
#define MKN_KUL_OS_NIXISH_FAULT_HPP_

#include <signal.h>
#include <ucontext.h>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <string_view>

#if defined(__linux__) && defined(__aarch64__)
#include <cstddef>
#include <cstring>
#endif

namespace mkn::kul::fault {

enum class Access : std::uint8_t { unknown = 0, read, write, execute };

constexpr std::string_view to_string(Access const a) {
  switch (a) {
    case Access::read:
      return "read";
    case Access::write:
      return "write";
    case Access::execute:
      return "execute";
    case Access::unknown:
      break;
  }
  return "access";
}

struct Fault {
  bool crash = false;       // by an access, not sent by a process (kill, raise, ...)
  void* address = nullptr;  // crash: what was accessed, null if the CPU does not say
  void* pc = nullptr;       // the instruction, null where not known
  Access access = Access::unknown;
};

namespace detail {

struct Registers {
  bool trap = true;  // stopped by an access: false only where the registers can tell
  std::uintptr_t pc = 0;
  Access access = Access::unknown;
};

// x86's page fault error code
constexpr Access x86_access(std::uint64_t const error) {
  if (error & 0x10) return Access::execute;
  return error & 0x2 ? Access::write : Access::read;
}

// aarch64's exception syndrome register: the class of exception, data aborts have a write bit
constexpr Access arm64_access(std::uint64_t const esr) {
  auto const kind = (esr >> 26) & 0x3f;
  if (kind == 0x20 or kind == 0x21) return Access::execute;
  if (kind == 0x24 or kind == 0x25) return esr & 0x40 ? Access::write : Access::read;
  return Access::unknown;
}

inline Registers registers([[maybe_unused]] ucontext_t const& uc) {
  Registers r;
#if defined(__linux__) && (defined(__x86_64__) || defined(__i386__))
  auto const& regs = uc.uc_mcontext.gregs;
#if defined(__x86_64__)
  r.pc = static_cast<std::uintptr_t>(regs[REG_RIP]);
#else
  r.pc = static_cast<std::uintptr_t>(regs[REG_EIP]);
#endif
  if (regs[REG_TRAPNO] == 14)  // a page fault, the error code is another thing for others
    r.access = x86_access(static_cast<std::uint64_t>(regs[REG_ERR]));

#elif defined(__linux__) && defined(__aarch64__)
  r.pc = uc.uc_mcontext.pc;
  // the kernel's records {magic, size, ...}, ended by one of size 0
  auto const* const records = reinterpret_cast<std::byte const*>(uc.uc_mcontext.__reserved);
  for (std::size_t at = 0; at + 16 <= sizeof(uc.uc_mcontext.__reserved);) {
    std::uint32_t head[2];
    std::memcpy(head, records + at, sizeof head);
    if (head[1] == 0) break;
    if (head[0] == 0x45535201) {  // ESR_MAGIC
      std::uint64_t esr;
      std::memcpy(&esr, records + at + sizeof head, sizeof esr);
      r.access = arm64_access(esr);
      break;
    }
    at += head[1];
  }

#elif defined(__APPLE__) && defined(__x86_64__)
  r.pc = uc.uc_mcontext->__ss.__rip;
  auto const trap = uc.uc_mcontext->__es.__trapno;
  r.trap = trap == 13 or trap == 14;  // general protection, page fault
  if (trap == 14) r.access = x86_access(uc.uc_mcontext->__es.__err);

#elif defined(__APPLE__) && defined(__aarch64__)
  r.pc = __darwin_arm_thread_state64_get_pc(uc.uc_mcontext->__ss);
  r.access = arm64_access(uc.uc_mcontext->__es.__esr);
  r.trap = r.access != Access::unknown;
#endif
  return r;
}

}  // namespace detail

// context: a SA_SIGINFO handler's third argument
inline Fault decode(siginfo_t const& info, void const* const context) {
  Fault f;
  // sent signals are <= 0 on Linux, from 0x10001 (SI_USER) on BSD. macOS gives a sent SIGSEGV a
  //  crash's code, its registers tell. For sent ones si_addr is not set: on Linux it shares its
  //  bytes with si_pid
  f.crash = info.si_code > 0 and info.si_code < 0x10000;
  if (context) {
    auto const r = detail::registers(*static_cast<ucontext_t const*>(context));
    f.pc = reinterpret_cast<void*>(r.pc);
    f.crash = f.crash and r.trap;
    if (f.crash) f.access = r.access;
  }
  if (f.crash) f.address = info.si_addr;
  if (f.crash and f.access == Access::unknown and f.pc and f.pc == f.address)
    f.access = Access::execute;
  return f;
}

// in a signal handler, on the thread that crashed: only what is safe there. True if the access can
//  run again
using Server = bool (*)(Fault const&);

namespace detail {

inline void on_segv(int sig, siginfo_t* info, void* context);

// the handler there before. Never changed or freed once published: a thread may be in it
struct Previous {
  struct sigaction action{};
  std::atomic<bool> spent = false;  // it was SA_RESETHAND and has run
};

struct Servers {
  static Servers& get() {
    static Servers s;
    return s;
  }

  bool served(Fault const& f) const {
    if (f.crash)
      for (auto const& server : servers)
        if (auto const fn = server.load(); fn and fn(f)) return true;
    return false;
  }

  std::array<std::atomic<Server>, 8> servers{};
  std::atomic<Previous*> previous = nullptr;
};

inline thread_local bool passing_on = false;

inline void pass_on(int const sig, siginfo_t* const info, void* const context, bool const crash) {
  auto& previous = *Servers::get().previous.load();
  auto const& prev = previous.action;
  bool const with_info = prev.sa_flags & SA_SIGINFO;
  // whatever the flags, sa_handler and sa_sigaction are one
  bool const ignored = prev.sa_handler == SIG_IGN;
  if (ignored and !crash) return;  // a crash cannot be ignored

  bool usable = !ignored and prev.sa_handler != SIG_DFL;
  if (usable and !passing_on and (prev.sa_flags & SA_RESETHAND))
    usable = !previous.spent.exchange(true);
  if (usable and !passing_on) {  // passing_on: it crashed, or passes back to here
    passing_on = true;
    // the signals it would have had blocked
    sigset_t mask = static_cast<ucontext_t const*>(context)->uc_sigmask;
    for (int i = 1; i < NSIG; ++i)
      if (sigismember(&prev.sa_mask, i) == 1) sigaddset(&mask, i);
    if (!(prev.sa_flags & SA_NODEFER)) sigaddset(&mask, sig);
    pthread_sigmask(SIG_SETMASK, &mask, nullptr);
    if (with_info)
      prev.sa_sigaction(sig, info, context);
    else
      prev.sa_handler(sig);
    passing_on = false;
    return;
  }
  signal(sig, SIG_DFL);  // it happens again, and ends the process
  if (!crash) raise(sig);
}

inline void on_segv(int const sig, siginfo_t* const info, void* const context) {
  auto const err = errno;
  auto const f = decode(*info, context);
  if (!Servers::get().served(f)) pass_on(sig, info, context, f.crash);
  errno = err;
}

}  // namespace detail

// the SIGSEGV handler that asks the servers, put (back) in front of any other set since. Not to be
//  called by two threads at once. Their SA_RESETHAND is not known on macOS, sigaction does not
//  return it there
inline void install() {
  struct sigaction now{};
  sigaction(SIGSEGV, nullptr, &now);
  if ((now.sa_flags & SA_SIGINFO) and now.sa_sigaction == &detail::on_segv) return;
  auto* const previous = new detail::Previous;
  previous->action = now;
  detail::Servers::get().previous = previous;
  struct sigaction ours{};
  ours.sa_sigaction = &detail::on_segv;
  ours.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigfillset(&ours.sa_mask);
  sigaction(SIGSEGV, &ours, nullptr);
}

// asked about every crash from now on, in the order added; for good. Adding one again does nothing
inline void serve(Server const server) {
  auto& servers = detail::Servers::get().servers;
  for (auto& s : servers) {
    Server expected = nullptr;
    if (s.compare_exchange_strong(expected, server) or expected == server) return install();
  }
  throw std::runtime_error("mkn.kul fault: too many servers");
}

// whether a server made the access possible, for SIGSEGV handlers not passed on to
inline bool served(Fault const& f) { return detail::Servers::get().served(f); }

// no signals but SIGSEGV on this thread while it lives: for mutexes a server takes too, a signal
//  handler could crash while its thread holds one
struct SignalsBlocked {
  SignalsBlocked() {
    sigset_t all;
    sigfillset(&all);
    sigdelset(&all, SIGSEGV);
    pthread_sigmask(SIG_BLOCK, &all, &was);
  }
  ~SignalsBlocked() { pthread_sigmask(SIG_SETMASK, &was, nullptr); }
  SignalsBlocked(SignalsBlocked const&) = delete;
  SignalsBlocked& operator=(SignalsBlocked const&) = delete;

  sigset_t was;
};

}  // namespace mkn::kul::fault

#endif /* MKN_KUL_OS_NIXISH_FAULT_HPP_ */
