/**
 * part of LukasNalbach/string-utils
 *
 * MIT License
 *
 * Copyright (c) Lukas Nalbach
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/**
 * @file cpu_check.cpp
 * @brief linked into the executables of a build for the x86-64 level STRING_UTILS_X86_LEVEL (2, 3 or 4, see
 *        <prefix>_MARCH): before main, it ends the program with a message if the CPU lacks a feature of this level;
 *        compiled for the base level x86-64, so that it runs on every x86-64 CPU
 */

#include <cstdio>
#include <cstdlib>

#if defined(STRING_UTILS_X86_LEVEL) && (defined(__x86_64__) || defined(_M_X64))

#define STRING_UTILS_STR(x) #x
#define STRING_UTILS_XSTR(x) STRING_UTILS_STR(x)

namespace {

// the features of the level that __builtin_cpu_supports knows (it also checks that the operating system saves the
// registers of AVX and AVX-512)
bool cpu_supports_level()
{
    __builtin_cpu_init();
    bool ok = __builtin_cpu_supports("sse3") && __builtin_cpu_supports("ssse3") && __builtin_cpu_supports("sse4.1")
        && __builtin_cpu_supports("sse4.2") && __builtin_cpu_supports("popcnt");
#if STRING_UTILS_X86_LEVEL >= 3
    ok = ok && __builtin_cpu_supports("avx") && __builtin_cpu_supports("avx2") && __builtin_cpu_supports("bmi")
        && __builtin_cpu_supports("bmi2") && __builtin_cpu_supports("fma");
#endif
#if STRING_UTILS_X86_LEVEL >= 4
    ok = ok && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512cd") && __builtin_cpu_supports("avx512dq") && __builtin_cpu_supports("avx512vl");
#endif
    return ok;
}

// runs before the constructors of the other static objects, which may already use instructions of the level
__attribute__((constructor(101))) void check_cpu()
{
    if (cpu_supports_level()) return;
    std::fputs("error: this program is built for the x86-64 level v" STRING_UTILS_XSTR(STRING_UTILS_X86_LEVEL)
        ", which this CPU does not support; use a build for a lower level or build it from the source\n", stderr);
    std::_Exit(EXIT_FAILURE);
}

} // namespace

#endif
