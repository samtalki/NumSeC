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

#ifndef NSC_GRAY__
#define NSC_GRAY__

#include "nsc-tool.h"

namespace nsc {
    // Gray code index and bit data
    namespace gray {
        constexpr std::pair<std::array<uint32_t,OT_CHOICES_MAX>,
            std::array<uint32_t,OT_CHOICES_MAX>> gray_code() {
            std::array<uint32_t,OT_CHOICES_MAX> gray_ind{}, gray_bit{};
            gray_ind[0] = 0;
            gray_bit[0] = 0;
            for (uint32_t i = 1; i < OT_CHOICES_MAX; i++) {
                gray_ind[i] = i ^ (i >> 1); // binary to Gray
                uint32_t ind_diff = gray_ind[i] ^ gray_ind[i-1];
                gray_bit[i] = 0;
                while (ind_diff >>= 1) gray_bit[i]++; // get MSB of ind_diff
            }
            return {gray_ind, gray_bit};
        }
    }
    constexpr auto gray_code_data = gray::gray_code();
    constexpr auto gray_ind = gray_code_data.first;
    constexpr auto gray_bit = gray_code_data.second;
}

#endif // NSC_GRAY__