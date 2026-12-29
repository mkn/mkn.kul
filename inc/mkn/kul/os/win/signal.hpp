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
// IWYU pragma: private, include "mkn/kul/signal.hpp"
// IWYU pragma: friend ".*mkn/kul/os/win/.*"

#ifndef MKN_KUL_OS_WIN_SIGNAL_HPP_
#define MKN_KUL_OS_WIN_SIGNAL_HPP_

#include "mkn/kul/except.hpp"
#include "mkn/kul/log.hpp"
#include "mkn/kul/threads/def.hpp"

#include <DbgHelp.h>
#include <Windows.h>
#pragma comment(lib, "Dbghelp.lib")

inline void kul_real_se_handler(EXCEPTION_POINTERS* pExceptionInfo);

inline LONG WINAPI kul_top_level_exception_handler(PEXCEPTION_POINTERS pExceptionInfo) {
  kul_real_se_handler(pExceptionInfo);
  return (LONG)0L;
}

inline void kul_se_translator_function(unsigned int sig, EXCEPTION_POINTERS* pExceptionInfo) {
  kul_real_se_handler(pExceptionInfo);
}

inline void kul_sig_function_handler(uint16_t const& s);

inline BOOL WINAPI kul_sigint_function(DWORD d) {
  switch (d) {
    case CTRL_C_EVENT:
      kul_sig_function_handler(2);
      break;
    // case CTRL_BREAK_EVENT:
    //     printf("break\n");
    //     break;
    default:
      break;
  }
  return TRUE;
}

namespace mkn {
namespace kul {
namespace this_thread {
inline std::vector<std::string> stacktrace() {
  // #include "mkn/kul/os/win/src/signal/stacktrace.ipp"
  return std::vector<std::string>{};
}

inline void print_stacktrace() {
  for (auto const& s : stacktrace()) std::cout << s << std::endl;
}
}  // namespace this_thread

class Signal;

class SignalStatic {
 private:
  bool q = 0;
  std::vector<std::function<void(int)>> ab, in, se;
  friend class Signal;
  friend void ::kul_real_se_handler(EXCEPTION_POINTERS* pExceptionInfo);
  friend void ::kul_sig_function_handler(uint16_t const& s);
  static SignalStatic& INSTANCE() {
    static SignalStatic ss;
    return ss;
  }
  void intr(std::function<void(int)> const& f) {
    if (in.size() == 0)
      if (!SetConsoleCtrlHandler((PHANDLER_ROUTINE)kul_sigint_function, TRUE))
        KEXCEPTION("Unable to install signal handler!");
    in.push_back(f);
  }
};

class Signal {
 private:
  bool q = 0;
  std::vector<std::function<void(int)>> ab, in, se;
  friend class Signal;

 public:
  Signal() {
    _set_se_translator(kul_se_translator_function);
    SetUnhandledExceptionFilter(kul_top_level_exception_handler);
  }
  Signal& abrt(std::function<void(int16_t)> const& f) {
    mkn::kul::SignalStatic::INSTANCE().ab.push_back(f);
    return *this;
  }
  Signal& intr(std::function<void(int16_t)> const& f) {
    mkn::kul::SignalStatic::INSTANCE().intr(f);
    return *this;
  }
  Signal& segv(std::function<void(int16_t)> const& f) {
    mkn::kul::SignalStatic::INSTANCE().se.push_back(f);
    return *this;
  }

  void quiet() { mkn::kul::SignalStatic::INSTANCE().q = 1; }
};
}  // namespace kul
}  // namespace mkn

inline void kul_sig_function_handler(uint16_t const& s) {
  if (s == 2)
    for (auto& f : mkn::kul::SignalStatic::INSTANCE().in) f(s);
  if (s == 11)
    for (auto& f : mkn::kul::SignalStatic::INSTANCE().se) f(s);
}

inline void kul_real_se_handler(EXCEPTION_POINTERS* pExceptionInfo) {
  std::string const& tid(mkn::kul::this_thread::id());
  uint16_t sig = pExceptionInfo->ExceptionRecord->ExceptionCode;
  if (pExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
    kul_sig_function_handler(sig = 11);

  if (!mkn::kul::SignalStatic::INSTANCE().q) {
    HANDLE process = GetCurrentProcess();
    SymInitialize(process, NULL, TRUE);

    CONTEXT context_record = *pExceptionInfo->ContextRecord;

    STACKFRAME64 stack_frame;
    memset(&stack_frame, 0, sizeof(stack_frame));

#if defined(_ARM_)
    int mach = IMAGE_FILE_MACHINE_ARM;
    stack_frame.AddrPC.Offset = context_record.Pc;
    stack_frame.AddrFrame.Offset = context_record.Sp;
    stack_frame.AddrStack.Offset = context_record.R11;
#elif defined(_ARM64)
    int mach = 0;  // IMAGE_FILE_MACHINE_ARM64;
#elif defined(_WIN64)
    int mach = IMAGE_FILE_MACHINE_AMD64;
    stack_frame.AddrPC.Offset = context_record.Rip;
    stack_frame.AddrFrame.Offset = context_record.Rbp;
    stack_frame.AddrStack.Offset = context_record.Rsp;
#else
    int mach = IMAGE_FILE_MACHINE_I386;
    stack_frame.AddrPC.Offset = context_record.Eip;
    stack_frame.AddrFrame.Offset = context_record.Ebp;
    stack_frame.AddrStack.Offset = context_record.Esp;
#endif
    if (mach == 0) {
      KERR << "CANNOT WALK STACK <> UNSUPPORTED CPU";
      exit(sig);
    };

    stack_frame.AddrPC.Mode = AddrModeFlat;
    stack_frame.AddrFrame.Mode = AddrModeFlat;
    stack_frame.AddrStack.Mode = AddrModeFlat;

    SYMBOL_INFO* symbol;
    symbol = (SYMBOL_INFO*)calloc(sizeof(SYMBOL_INFO) + 256 * sizeof(char), 1);
    symbol->MaxNameLen = 255;
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    std::cout << "[bt] Stacktrace:" << std::endl;
    while (StackWalk64(mach, GetCurrentProcess(), GetCurrentThread(), &stack_frame, &context_record,
                       NULL, &SymFunctionTableAccess64, &SymGetModuleBase64, NULL)) {
      DWORD64 displacement = 0;
      if (SymFromAddr(process, (DWORD64)stack_frame.AddrPC.Offset, &displacement, symbol)) {
        DWORD dwDisplacement;
        IMAGEHLP_LINE64 line;
        IMAGEHLP_MODULE64 moduleInfo;
        ZeroMemory(&moduleInfo, sizeof(IMAGEHLP_MODULE64));
        moduleInfo.SizeOfStruct = sizeof(moduleInfo);

        std::cout << "[bt] ";
        if (::SymGetModuleInfo64(process, symbol->ModBase, &moduleInfo))
          std::cout << moduleInfo.ModuleName << " ";

        std::cout << symbol->Name << " + [0x" << std::hex << displacement << "]";

        if (SymGetLineFromAddr64(process, (DWORD64)stack_frame.AddrPC.Offset, &dwDisplacement, &line))
          std::cout << " - " << line.FileName << ": " << std::to_string(line.LineNumber);
        else
          std::cout << " - ??:";
        std::cout << std::endl;
      }
    }
  }
  exit(sig);
}

#endif /* MKN_KUL_OS_WIN_SIGNAL_HPP_ */
