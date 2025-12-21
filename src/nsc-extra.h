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

#ifndef NSC_EXTRA__
#define NSC_EXTRA__

#include "nsc.h"
#include <functional> // std::function

namespace nsc {
BoolArray bool_subset(const BoolArray &arr, int i, int j);

void bool_assign_subset(BoolArray &arr, const BoolArray &other, int i, int j);

BoolArray boolmat_subset(const BoolArray &arr, int dim1, int dim2, int i1, int j1,
    int i2, int j2);

void boolmat_assign_subset(BoolArray &arr, int dim1, int dim2, const BoolArray &other,
    int i1, int j1, int i2, int j2);

F32Array fp_subset(const F32Array &arr, int i, int j);

void fp_assign_subset(F32Array &arr, const F32Array &other, int i, int j);

F32Array fpmat_subset(const F32Array &arr, int dim1, int dim2, int i1, int j1, int i2,
    int j2);

void fpmat_assign_subset(F32Array &arr, int dim1, int dim2, const F32Array &other, int i1,
    int j1, int i2, int j2);

BoolArray repeat_core(const BoolArray& x, int dim1, int dim2, int n1, int n2);

F32Array repeat_core(const F32Array& x, int dim1, int dim2, int n1, int n2);

F32Array vcat(const vector<F32Array>& x);

F32Array bin_red(NSCtool *tool, const vector<F32Array> &x,
    const std::function<F32Array(NSCtool*,F32Array,F32Array)> &bin_op);

F32Array max_in_each(NSCtool *tool, const vector<F32Array> &x);

F32Array min_in_each(NSCtool *tool, const vector<F32Array> &x);

F32Array sum_in_each(NSCtool *tool, const vector<F32Array> &x);

F32Array fpmat_transpose(const F32Array &x, int dim1, int dim2);

F32Array dot_product(NSCtool *tool, const vector<F32Array> &x,
    const vector<F32Array> &y);

F32Array matmul(NSCtool *tool, const F32Array &x, const F32Array &y,
    int dim1, int dim2, int dim3, int chunk_exp = 16);

F32Array relu(NSCtool *tool, const F32Array &x);
} // namespace nsc


#endif // NSC_EXTRA__