/*
Copyright 2025 Daniel J. Turizo Arteaga

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

#ifndef NSC_LFSR__
#define NSC_LFSR__

#ifdef __x86_64__
#include <immintrin.h>
#elif __aarch64__
#include "extern/sse2neon/sse2neon.h" // maps SSE intrinsics to ARM NEON
#endif

namespace nsc {

// Linear feedback shift register with 16 states and the following characteristic polynomial:
// p(x) = x^16 + x^14 + x^13 + x^11 + 1.
// This polynomial is primitive and thus irreducible. Let A be the companion matrix of p(x) (in
// Galois form), then A^0, ... , A^15 form a family of matrices in GF(2) whose non-zero linear
// combinations are always invertible.

const static __m128i lfsr16_mask = _mm_set_epi64x(0x00FFFFFFFFFFFFFF, 0xFFFFFF00FF0000FF);

#ifdef __x86_64__
__attribute__((target("ssse3")))
#endif
inline __m128i lfsr16_step(__m128i x) {
    return _mm_xor_si128(_mm_srli_si128(x, 1), _mm_shuffle_epi8(x, lfsr16_mask));
}

#ifdef __x86_64__
__attribute__((target("ssse3")))
#endif
inline __m128i lfsr16_step_add(__m128i x, __m128i y) {
    return _mm_xor_si128(nsc::lfsr16_step(x), y);
}

// Linear feedback shift register with 128 states and the following characteristic polynomial:
// p(x) = x^128 + x^127 + x^126 + x^121 + 1
// This polynomial is primitive and thus irreducible, Let A be the companion matrix of p(x) (in
// Galois form), then A^0, ... , A^127 form a family of matrices in GF(2) whose non-zero linear
// combinations are always invertible.

// The 128-state LFSR is unused. Its `x >>= 1` on __m128i compiles under GCC's
// vector type but not under sse2neon, so guard it out on non-x86.
#ifdef __x86_64__
inline __m128i lfsr128_step(__m128i x) {
    bool b0 = ((char*)(&x))[0] & 1;
    x >>= 1;
    ((char*)(&x))[15] ^= b0 ? 0b10000000 : 0;
    ((char*)(&x))[0]  ^= b0 ? 0b01000011 : 0;
    return x;
}

__attribute__((target("sse2")))
inline __m128i lfsr128_step_add(__m128i x, __m128i y) {
    return _mm_xor_si128(nsc::lfsr128_step(x), y);
}
#endif

} // namespace nsc

#endif // NSC_LFSR__