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

#ifndef NSC__
#define NSC__

#include "nsc-core.h"
#include "nsc-reveal.h"

namespace nsc {
BoolArray NOT(NSCtool *tool, BoolArray &&x);

BoolArray NOT(NSCtool *tool, const BoolArray &x);

BoolArray XOR(NSCtool *tool, const BoolArray &x, const BoolArray &y);

BoolArray AND(NSCtool *tool, const BoolArray &x, const BoolArray &y);

BoolArray OR(NSCtool *tool, const BoolArray &x, const BoolArray &y);

BoolArray if_else(NSCtool *tool, const BoolArray &cond, const BoolArray &x,
    const BoolArray &y);

F32Array if_else(NSCtool *tool, const BoolArray &cond, const F32Array &x,
    const F32Array &y);

BoolArray LT(NSCtool *tool, const F32Array &x, const F32Array &y);

BoolArray GT(NSCtool *tool, const F32Array &x, const F32Array &y);

BoolArray EQ(NSCtool *tool, const F32Array &x, const F32Array &y);

BoolArray LE(NSCtool *tool, const F32Array &x, const F32Array &y);

BoolArray GE(NSCtool *tool, const F32Array &x, const F32Array &y);

BoolArray NEQ(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array flipsign(NSCtool *tool, const F32Array &x);

F32Array abs(NSCtool *tool, const F32Array &x);

F32Array min(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array max(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array add(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array sub(NSCtool *tool, const F32Array &x, const F32Array &y);

template<bool do_square = false>
F32Array mul(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array div(NSCtool *tool, const F32Array &x, const F32Array &y);

F32Array sqrt(NSCtool *tool, const F32Array &x);

F32Array square(NSCtool *tool, const F32Array &x);

F32Array log(NSCtool *tool, const F32Array &x);
} // namespace nsc

#endif // NSC__