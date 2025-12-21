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

#ifndef NSC_REVEAL__
#define NSC_REVEAL__

#include "nsc-core.h"

template <typename T>
void reveal(nsc::NSCtool *tool, int party_, T* x, int x_bits, int xor_bits = 0);

void reveal(nsc::NSCtool *tool, int party_, const nsc::F32Array& x);

#endif // NSC_REVEAL__