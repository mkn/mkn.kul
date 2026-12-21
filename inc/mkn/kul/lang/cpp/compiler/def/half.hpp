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
#ifndef MKN_KUL_LANG_CPP_COMPILER_DEF_HALF_HPP_
#define MKN_KUL_LANG_CPP_COMPILER_DEF_HALF_HPP_

#include <version>  // _GLIBCXX_RELEASE

// the compiler's own half types: doc/mkn/kul/precision.md, "Half types: where they exist"
//
//  mkn::kul::float16   IEEE-754 binary16 (_Float16), MKN_KUL_HAVE_FLOAT16 1 where declared
//  mkn::kul::bfloat16  bfloat16 (__bf16), MKN_KUL_HAVE_BFLOAT16 1 where declared
//
//  otherwise not declared and the macro 0; define a macro 0 before including mkn.kul to not
//  declare it. Storage everywhere they exist, arithmetic native only where the hardware has it
//
//  gcc:   __FLT16_MANT_DIG__ / __BFLT16_MANT_DIG__ predefined where the target has the type
//  clang: __FLT16_MANT_DIG__ likewise (x86, AArch64, CUDA and HIP device code); __bf16 with no
//          macro, arithmetic since 17 (x86, AArch64, NVPTX, AMDGPU). Apple clang's versions
//          differ: not detected. Not on the MSVC ABI (clang-cl, *-windows-msvc): its float
//          conversions call compiler-rt's builtins (__truncsfbf2), which link.exe / lld-link do
//          not link by default; nor with libstdc++ before 13, whose libgcc, the runtime clang
//          links then, has no __truncsfbf2 (since GCC 13)
//  nvcc:  the host compiler's, host code only: device code refuses _Float16 (CUDA's __half /
//          __nv_bfloat16 there)
//  MSVC:  none

#if !defined(MKN_KUL_HAVE_FLOAT16)
#if defined(__FLT16_MANT_DIG__)
#define MKN_KUL_HAVE_FLOAT16 1
#else
#define MKN_KUL_HAVE_FLOAT16 0
#endif
#endif

#if !defined(MKN_KUL_HAVE_BFLOAT16)
#if defined(__BFLT16_MANT_DIG__)
#define MKN_KUL_HAVE_BFLOAT16 1
#elif defined(__clang__) && !defined(__apple_build_version__) && !defined(_MSC_VER) && \
    __clang_major__ >= 17 && (!defined(_GLIBCXX_RELEASE) || _GLIBCXX_RELEASE >= 13) && \
    (defined(__x86_64__) || defined(__aarch64__) || defined(__NVPTX__) || defined(__AMDGPU__))
#define MKN_KUL_HAVE_BFLOAT16 1
#else
#define MKN_KUL_HAVE_BFLOAT16 0
#endif
#endif

namespace mkn::kul {

#if MKN_KUL_HAVE_FLOAT16
using float16 = _Float16;
#endif

#if MKN_KUL_HAVE_BFLOAT16
using bfloat16 = __bf16;
#endif

}  // namespace mkn::kul

#endif /* MKN_KUL_LANG_CPP_COMPILER_DEF_HALF_HPP_ */
