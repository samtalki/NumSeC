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

#include "nsc-extra.h"
#include <cmath>
#include <algorithm>

namespace nsc {

inline void unsafe_copy(BoolArray &arr, int i, const BoolArray &other, int j, int sz) {
    memcpy(&(arr.data[i]), &(other.data[j]), sz * sizeof(uint8_t));
}

inline void unsafe_copy(F32Array &arr, int i, const F32Array &other, int j, int sz) {
    memcpy(&(arr.s[i]), &(other.s[j]), sz * sizeof(uint8_t));
    memcpy(&(arr.nb[i]), &(other.nb[j]), sz * sizeof(uint8_t));
    memcpy(&(arr.ib[i]), &(other.ib[j]), sz * sizeof(uint8_t));
    memcpy(&(arr.zb[i]), &(other.zb[j]), sz * sizeof(uint8_t));
    memcpy(&(arr.m[i]), &(other.m[j]), sz * sizeof(uint32_t));
    memcpy(&(arr.e[i]), &(other.e[j]), sz * sizeof(uint16_t));
}

inline void unsafe_set_pointer(F32Array &arr, const F32Array &other, int j) {
    arr.s = &(other.s[j]);
    arr.nb = &(other.nb[j]);
    arr.ib = &(other.ib[j]);
    arr.zb = &(other.zb[j]);
    arr.m = &(other.m[j]);
    arr.e = &(other.e[j]);
}

inline void unsafe_release_pointer(F32Array &arr) {
    arr.s = nullptr;
    arr.nb = nullptr;
    arr.ib = nullptr;
    arr.zb = nullptr;
    arr.m = nullptr;
    arr.e = nullptr;
}

BoolArray bool_subset(const BoolArray &arr, int i, int j) {
    assert(i >= 0 && j <= arr.size && i < j);
    int sz = j - i;
    BoolArray ret(sz, arr.is_locally_public, arr.is_secret_share);
    unsafe_copy(ret, 0, arr, i, sz);
    return std::move(ret);
}

void bool_assign_subset(BoolArray &arr, const BoolArray &other, int i, int j) {
    assert(arr.is_secret_share == other.is_secret_share);
    assert(i >= 0 && j <= arr.size && i < j);
    int sz = j - i;
    assert(other.size == sz);
    memcpy(&(arr.data[i]), other.data, sz * sizeof(uint8_t));
    arr.is_locally_public ^= other.is_locally_public;
    return;
}

BoolArray boolmat_subset(const BoolArray &arr, int dim1, int dim2,
int i1, int j1, int i2, int j2) {
    assert(arr.size == dim1*dim2);
    assert(i1 >= 0 && j1 <= dim1 && i1 < j1);
    assert(i2 >= 0 && j2 <= dim2 && i2 < j2);
    int sz1 = j1 - i1;
    BoolArray ret(sz1*(j2 - i2), arr.is_locally_public, arr.is_secret_share);
    int offset_ret = 0;
    int offset_arr = dim1*i2 + i1;
    for (int k = i2; k < j2; k++) {
        memcpy(&(ret.data[offset_ret]), &(arr.data[offset_arr]), sz1 * sizeof(uint8_t));
        offset_ret += sz1;
        offset_arr += dim1;
    }
    return std::move(ret);
}

void boolmat_assign_subset(BoolArray &arr, int dim1, int dim2, const BoolArray &other,
int i1, int j1, int i2, int j2) {
    assert(arr.size == dim1*dim2);
    assert(arr.is_secret_share == other.is_secret_share);
    assert(i1 >= 0 && j1 <= dim1 && i1 < j1);
    assert(i2 >= 0 && j2 <= dim2 && i2 < j2);
    int sz1 = j1 - i1;
    assert(other.size == sz1*(j2 - i2));
    int offset_arr = dim1*i2 + i1;
    int offset_other = 0;
    for (int k = i2; k < j2; k++) {
        memcpy(&(arr.data[offset_arr]), &(other.data[offset_other]), sz1 * sizeof(uint8_t));
        offset_arr += dim1;
        offset_other += sz1;
    }
    arr.is_locally_public ^= other.is_locally_public;
    return;
}

F32Array fp_subset(const F32Array &arr, int i, int j) {
    assert(i >= 0 && j <= arr.size && i < j);
    int sz = j - i;
    F32Array ret(sz, arr.is_locally_public, arr.is_secret_share);
    unsafe_copy(ret, 0, arr, i, sz);
    return std::move(ret);
}

void fp_assign_subset(F32Array &arr, const F32Array &other, int i, int j) {
    assert(arr.is_secret_share == other.is_secret_share);
    assert(i >= 0 && j <= arr.size && i < j);
    int sz = j - i;
    assert(other.size == sz);
    unsafe_copy(arr, i, other, 0, sz);
    arr.is_locally_public ^= other.is_locally_public;
    return;
}

F32Array fpmat_subset(const F32Array &arr, int dim1, int dim2, int i1, int j1, int i2,
    int j2) {
    assert(arr.size == dim1*dim2);
    assert(i1 >= 0 && j1 <= dim1 && i1 < j1);
    assert(i2 >= 0 && j2 <= dim2 && i2 < j2);
    int sz1 = j1 - i1;
    F32Array ret(sz1*(j2 - i2), arr.is_locally_public, arr.is_secret_share);
    int offset_ret = 0;
    int offset_arr = dim1*i2 + i1;
    for (int k = i2; k < j2; k++) {
        unsafe_copy(ret, offset_ret, arr, offset_arr, sz1);
        offset_ret += sz1;
        offset_arr += dim1;
    }
    return std::move(ret);
}

void fpmat_assign_subset(F32Array &arr, int dim1, int dim2, const F32Array &other,
int i1, int j1, int i2, int j2) {
    assert(arr.size == dim1*dim2);
    assert(arr.is_secret_share == other.is_secret_share);
    assert(i1 >= 0 && j1 <= dim1 && i1 < j1);
    assert(i2 >= 0 && j2 <= dim2 && i2 < j2);
    int sz1 = j1 - i1;
    assert(other.size == sz1*(j2 - i2));
    int offset_arr = dim1*i2 + i1;
    int offset_other = 0;
    for (int k = i2; k < j2; k++) {
        unsafe_copy(arr, offset_arr, other, offset_other, sz1);
        offset_arr += dim1;
        offset_other += sz1;
    }
    arr.is_locally_public ^= other.is_locally_public;
    return;
}

// Repeating a secure Bool array
BoolArray repeat_core(const BoolArray& x, int dim1, int dim2, int n1, int n2) {
    assert(dim1 > 0 && dim2 > 0 && n1 > 0 && n2 > 0);
    assert(x.size == dim1 * dim2);
    BoolArray ret(dim1*n1*dim2*n2, x.is_locally_public, x.is_secret_share);
    // Repeat over first dimension first
    int j_step = dim1 * n1;
    for (int i = 0; i < n1; i++) for (int j = 0; j < dim2; j++) {
        memcpy(&(ret.data[j*j_step + i*dim1]), &(x.data[j*dim1]), dim1 * sizeof(uint8_t));
    }
    // Repeat over second dimension, as a vector concatenation
    int i_step = dim1 * n1 * dim2;
    for (int i = 1; i < n2; i++) {
        memcpy(&(ret.data[i*i_step]), ret.data, i_step * sizeof(uint8_t));
    }
    return std::move(ret);
}

// Repeating a secure floating point array
F32Array repeat_core(const F32Array& x, int dim1, int dim2, int n1, int n2) {
    assert(dim1 > 0 && dim2 > 0 && n1 > 0 && n2 > 0);
    assert(x.size == dim1 * dim2);
    F32Array ret(dim1*n1*dim2*n2, x.is_locally_public, x.is_secret_share);
    // Repeat over first dimension first
    int j_step = dim1 * n1;
    for (int i = 0; i < n1; i++) for (int j = 0;  j < dim2; j++) {
        unsafe_copy(ret, j*j_step + i*dim1, x, j*dim1, dim1);
    }
    // Repeat over second dimension, as a vector concatenation
    int i_step = dim1 * n1 * dim2;
    for (int i = 1; i < n2; i++) {
        unsafe_copy(ret, i*i_step, ret, 0, i_step);
    }
    return std::move(ret);
}

// Vertically concatenate input arrays
F32Array vcat(const vector<F32Array>& x) {
    int N = x.size();
    int sz = x[0].size;
    bool is_locally_public_ = x[0].is_locally_public;
    bool is_secret_share_ = x[0].is_secret_share;
    assert(N > 0 && sz > 0);
    for (int i = 1; i < N; i++) {
        sz += x[i].size;
        is_locally_public_ ^= x[i].is_locally_public;
        assert(x[i].size > 0);
        assert(is_secret_share_ == x[i].is_secret_share);
    }
    F32Array ret(sz, is_locally_public_, is_secret_share_);
    int offset = 0;
    for (int i = 0; i < N; i++) {
        int n = x[i].size;
        unsafe_copy(ret, offset, x[i], 0, n);
        offset += n;
    }
    return ret;
}

// Reduce each array of the input to a scalar by applying a binary operation its entries.
// WARN: the operation must be associative AND commutative.
F32Array bin_red(NSCtool *tool, const vector<F32Array> &x,
    const std::function<F32Array(NSCtool*,F32Array,F32Array)> &bin_op) {
    int dim2 = x.size();
    int dim1 = x[0].size;
    assert(dim1 > 0 && dim2 > 0);
    for (int k = 1; k < dim2; k++) {
        assert(x[k].is_secret_share == true);
        assert(x[k].size == dim1);
    }

    // If dim1 = 1 then we just need to concatenate
    if (dim1 == 1) return vcat(x);

    // Split entries of the arrays into left-hand-side terms and right-hand-side terms of the
    // sum. We store residual terms that appear if the aaray size is odd.
    int n_sum = dim1/2, n_res = 0, sum_ind = 0;
    F32Array lhs(n_sum*dim2); // will not be locally public all iterations
    F32Array rhs(n_sum*dim2); // will not be locally public all iterations
    F32Array res_terms(dim2); // will not be locally public all iterations
    for (int k = 0; k < dim2; k++) {
        unsafe_copy(lhs, sum_ind, x[k], 0, n_sum);
        unsafe_copy(rhs, sum_ind, x[k], n_sum, n_sum);
        sum_ind += n_sum;
    }
    if ((dim1 % 2) != 0) {
        n_res = 1;
        for (int k = 0; k < dim2; k++)
            unsafe_copy(res_terms, k, x[k], dim1-1, 1);
    }

    // Apply the binary operator iteratively until each array has less than 4 elements
    while (n_sum > 1) {
        F32Array out = bin_op(tool, lhs, rhs);
        // We store the first n_sum/2 terms of out in lhs and the following n_sum/2 terms in in
        // rhs. If n_sum is odd then there will be one residual term in out after this. In that
        // case, if we have previous residual terms we move them to lhs, and the residual terms
        // of out are moved to rhs. Id we don't have previous residual terms we store the ones
        // from out in res_terms for a later iteration.
        int n_sum_half = n_sum/2; // = floor(n_sum/2.0)
        int n_sum_new = n_sum_half + ((n_sum % 2) != 0 && n_res != 0);
        int out_ind = 0;
        sum_ind = 0;
        for (int k = 0; k < dim2; k++) {
            unsafe_copy(lhs, sum_ind, out, out_ind, n_sum_half);
            unsafe_copy(rhs, sum_ind, out, out_ind + n_sum_half, n_sum_half);
            out_ind += n_sum;
            sum_ind += n_sum_new;
        }
        if (n_sum_new > n_sum_half) {
            out_ind = n_sum - 1;
            sum_ind = n_sum_new - 1;
            for (int k = 0; k < dim2; k++) {
                unsafe_copy(lhs, sum_ind, res_terms, k, 1);
                unsafe_copy(rhs, sum_ind, out, out_ind, 1);
                out_ind += n_sum;
                sum_ind += n_sum_new;
            }
            n_res = 0;
        } else if ((n_sum % 2) != 0) {
            out_ind = n_sum - 1;
            for (int k = 0; k < dim2; k++) {
                unsafe_copy(res_terms, k, out, out_ind, 1);
                out_ind += n_sum;
            }
            n_res = 1;
        }
        n_sum = n_sum_new; // new current amount of terms to sum
        // Change the sizes of lhs and rhs
        lhs.size = n_sum*dim2;
        rhs.size = n_sum*dim2;
    }

    // At this point the current number of elements per array is either 2 or 3.
    if (n_res != 0) rhs = bin_op(tool, rhs, res_terms);

    // At this point current number of elements per array is 2.
    return bin_op(tool, lhs, rhs);
}

F32Array max_in_each(NSCtool *tool, const vector<F32Array> &x) {
    return bin_red(tool, x, max);
}
F32Array min_in_each(NSCtool *tool, const vector<F32Array> &x) {
    return bin_red(tool, x, min);
}
F32Array sum_in_each(NSCtool *tool, const vector<F32Array> &x) {
    return bin_red(tool, x, add);
}

F32Array dot_product(NSCtool *tool, const vector<F32Array> &x,
    const vector<F32Array> &y) {
    int dim2 = x.size();
    int dim1 = x[0].size;
    assert(dim1 > 0 && dim2 > 0);
    assert(y.size() == dim2);
    assert(y[0].size == dim1);
    for (int k = 1; k < dim2; k++) {
        assert(x[k].is_secret_share == true);
        assert(x[k].size == dim1);
        assert(y[k].is_secret_share == true);
        assert(y[k].size == dim1);
    }

    // Concatenate x and y into a single array each, and compute the product
    F32Array mul_out = mul(tool, vcat(x), vcat(y));

    // Make an std::vector with F32Array objects pointing to the results of each product, and
    // compute the sum over the elements of each array.
    vector<F32Array> z(dim2);
    for (int k = 0; k < dim2; k++) {
        z[k] = F32Array();
        z[k].size = dim1;
        unsafe_set_pointer(z[k], mul_out, k*dim1);
    }
    F32Array ret = sum_in_each(tool, z);

    // Release pointer before returing the result, to avoid a double free during object
    // destruction.
    for (int k = 0; k < dim2; k++) unsafe_release_pointer(z[k]);

    return std::move(ret);
}

// We assume column-major order
F32Array fpmat_transpose(const F32Array &x, int dim1, int dim2) {
    assert(dim1 > 0 && dim2 > 0);
    assert(x.size == dim1 * dim2);
    F32Array ret(x.size, x.is_locally_public, x.is_secret_share);
    for (int i = 0; i < dim2; i++) {
        for (int j = 0; j < dim1; j++) {
            int ind_ret = j*dim2 + i;
            int ind_x = i*dim1 + j;
            ret.s[ind_ret] = x.s[ind_x];
            ret.nb[ind_ret] = x.nb[ind_x];
            ret.ib[ind_ret] = x.ib[ind_x];
            ret.zb[ind_ret] = x.zb[ind_x];
            ret.m[ind_ret] = x.m[ind_x];
            ret.e[ind_ret] = x.e[ind_x];
        }
    }
    return std::move(ret);
}

F32Array matmul(NSCtool *tool, const F32Array &x, const F32Array &y,
    int dim1, int dim2, int dim3, int chunk_exp) {
    assert(dim1 > 0 && dim2 > 0 && dim3 > 0);
    assert(x.size == dim1 * dim2);
    assert(y.size == dim2 * dim3);
    assert(x.is_secret_share == true);
    assert(y.is_secret_share == true);
    assert(0 <= chunk_exp && chunk_exp <= 31);

    int N = dim1*dim3; int n = dim2;
    int chunk_size = 1 << chunk_exp;
    int rows_per_batch = std::ceil(chunk_size/double(n));

    F32Array xt = fpmat_transpose(x, dim1, dim2);
    vector<F32Array> prod_x(N), prod_y(N);
    for (int i = 0 ; i < dim1 ; i++) {
        for (int j = 0 ; j < dim3 ; j++) {
            int ind = j*dim1 + i;
            prod_x[ind] = F32Array();
            prod_x[ind].size = n;
            prod_y[ind] = F32Array();
            prod_y[ind].size = n;

            // Take pointer from inputs to avoid allocations
            // WARN: This means 'prod_x' shares memory with 'xt' and 'prod_y' with 'y'. We have
            // to clean 'prod_x' and 'prod_y' pointers after computing the outputs in order for
            // the destructors to work properly.
            unsafe_set_pointer(prod_x[ind], xt, i*dim2);
            unsafe_set_pointer(prod_y[ind], y, j*dim2);
        }
    }

    // Compute output
    F32Array ret(dim1*dim3);
    for (int i = 0; i < N; i += rows_per_batch) {
        int j = std::min(i + rows_per_batch, N);
        vector<F32Array> prod_x_i = {prod_x.begin() + i, prod_x.begin() + j};
        vector<F32Array> prod_y_i = {prod_y.begin() + i, prod_y.begin() + j};
        F32Array ret_i = dot_product(tool, prod_x_i, prod_y_i);
        unsafe_copy(ret, i, ret_i, 0, j-i);
    }

    // Release pointeras from 'prod_x' and 'prod_y'
    for (int ind = 0; ind < N; ind++) {
        unsafe_release_pointer(prod_x[ind]);
        unsafe_release_pointer(prod_y[ind]);
    }

    return std::move(ret);
}

F32Array relu(NSCtool *tool, const F32Array &x) {
    // Rectified linear unit f(x) = max(x,0)
    int sz = x.size;
    float zero = 0.0;
    F32Array zero_vec = repeat_core(input(tool, nsc::PUBLIC, 1, &zero), 1, 1, sz, 1);
    std::vector<const F32Array *> choices = {&x, &zero_vec};
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    F32Array ret = filter(tool, 0, choices, x.s, sz, 1);
    memcpy(ret.nb, x.nb, sz * sizeof(uint8_t));
    return std::move(ret);
}

} // namespace nsc
