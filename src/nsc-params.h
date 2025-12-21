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

#ifndef NSC_PARAMS__
#define NSC_PARAMS__

namespace nsc {
    // Parameters
    constexpr static uint32_t PUBLIC = 0;
    constexpr static uint32_t ALICE = 1;
    constexpr static uint32_t BOB = 2;
    constexpr static uint32_t OT_BW_X = 8;
    constexpr static uint32_t MSG_SIZE = 2;
    constexpr static uint64_t OT_CHOICES_MAX = (uint64_t(1) << OT_BW_X);
    static_assert(1 < OT_CHOICES_MAX);
    constexpr bool REFILL_ROT_BUFFER = true;
    constexpr bool WAIT_ROT_BATCH_TASK = false;
    constexpr bool PARALLEL_EXECUTION = true;
}

#endif // NSC_PARAMS__