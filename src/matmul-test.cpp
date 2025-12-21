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

#include "extern/ArgMapping/ArgMapping.h"
#include "nsc.h"
#include "nsc-extra.h"
#include <cstdint>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <cfloat>
#include <math.h>
#include <cmath>
#include <thread>

using namespace nsc;

// We require at leat 24 bits of randomness
static_assert(RAND_MAX >= (1 << 24) - 1);
// We require base 2 for floats!
static_assert(FLT_RADIX == 2);
// We require IEE574 standard for floats!
static_assert(std::numeric_limits<float>::is_iec559);
// We require 'float' and 'uint32_t' to have the same size and alignment
static_assert(sizeof(float) == sizeof(uint32_t));
static_assert(alignof(float) == alignof(uint32_t));
// We require 'float' to have 24 mantissa bits (only 23 of those are explicitly stored)
static_assert(std::numeric_limits<float>::radix == 2);
static_assert(std::numeric_limits<float>::digits == 24);
// We require 'double' to have 53 mantissa bits (only 52 of those are explicitly stored)
static_assert(std::numeric_limits<double>::radix == 2);
static_assert(std::numeric_limits<double>::digits == 53);

const double mant_size = ldexp(1, 24);
float round2float(double x) {
    // Performs double to float nearest rounding with round-ties-to-away rule and flush-to-zero
    if (!std::isfinite(x)) return float(x);
    int exp;
    double mant = frexp(x, &exp);
    float fl_mant = (exp - 1 <= -127) ? 0.0 : std::round(mant * mant_size) / mant_size;
    return ldexpf(fl_mant, exp);
}

int party, port = 32000;
std::string address = "127.0.0.1";

// Change the value of 'operation' to test different floating point operations
int operation = 0; // test all operations

int dim1 = 100;
int ind = 0;
uint64_t q_size = 1e7/4;

unsigned seed = 0;
// unsigned seed = 20251220;
std::mt19937 re(seed);
std::uniform_int_distribution<uint32_t> gen(0, (uint64_t(1) << 32) - 1);

void time_fun(NSCtool *counter, std::function<void()> f, bool include_rOTs = false) {
    int party = counter->party;
    uint64_t comm_start = counter->get_full_comm(include_rOTs);
    uint64_t initial_rounds = counter->get_full_rounds();
    auto initial_n_rOTs = counter->get_full_n_rOTs();
    ctrack::clear_a_store();
    auto begin = std::chrono::high_resolution_clock::now();
    f();
    auto end = std::chrono::high_resolution_clock::now();
    summary_print();
    auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end-begin).count();
    auto final_n_rOTs = counter->get_full_n_rOTs();
    uint64_t send_n_rOTs = final_n_rOTs.first - initial_n_rOTs.first;
    uint64_t recv_n_rOTs = final_n_rOTs.second - initial_n_rOTs.second;
    printf("[%d] func. time   : %.6f seconds\n", party, duration / 1.0e9);
    printf("[%d] func. comm.  : %lld bits\n", party,
        8*(counter->get_full_comm(include_rOTs) - comm_start));
    printf("[%d] trunc. comm. : %lld bits\n", party, 1*(counter->trunc_bits)); // TODO: delete
    printf("[%d] func. rounds : %lld\n", party, counter->get_full_rounds() - initial_rounds);
    #ifndef SECFLOAT_OT_PACK__
        printf("[%d] func. # rOTs : send = %lld,\t recv = %lld,\t total = %lld\n",
            party, send_n_rOTs, recv_n_rOTs, send_n_rOTs + recv_n_rOTs);
    #endif
    fflush(stdout); // print immediately
    return;
}

const uint32_t bit8_mask = (1 << 8) - 1;
const uint32_t bit9_mask = (1 << 9) - 1;
const uint32_t bit23_mask = (1 << 23) - 1;
const uint32_t bit24_mask = (1 << 24) - 1;
void fill_vectors(std::vector<float> &inA, std::vector<float> &inB) {
    int sz_A = inA.size(), sz_B = inB.size();
    int imax = sz_A + sz_B;
    for (int i = 0; i < imax; i++) {
        uint32_t sign = gen(re) & 1;
        uint32_t exp = gen(re) & bit8_mask;
        uint32_t mantissa = gen(re) & bit23_mask;
        // Make equal chances of having Inf or NaN
        mantissa = (exp == 255 && (gen(re) & 1)) ? uint32_t(0) : mantissa;
        uint32_t float_raw = (sign << 31) | (exp << 23) | mantissa;
        // Cast pointers as 'char*' to satisfy strict aliasing.
        char* dest = (i < sz_A) ? (char*)(&(inA[i])) : (char*)(&(inB[i-sz_A]));
        memcpy(dest, (char*)(&float_raw), sizeof(float));
    }
}

void check_log(NSCtool *tool, int data_party) {
    uint32_t exp_start = dim1;
    uint32_t n_exp = seed;
    uint32_t exp_end = std::min<uint32_t>(exp_start + n_exp, 256);
    std::string k_line = "\rprogress = %d/%d          ";
    float log_out_last = -INFINITY;
    int edge_cases[255];
    bool pass_all[255];
    bool is_monotone[255];
    for (uint32_t exp_k = exp_start; exp_k < exp_end; exp_k++) {
        if (tool->party == data_party) {
            printf("EXPONENT = %3d --------------------------\n", exp_k);
        }
        // Generate all possible mantissas with a fixed exponent
        uint32_t e_mask = (1 << 8) - 1;
        uint32_t exp = exp_k;
        exp &= e_mask;
        exp <<= 23;
        // uint32_t head_bits = 10;
        // uint32_t head_bits = 20;
        uint32_t head_bits = 17;
        // uint32_t kmax = (1 << 3);
        uint32_t kmax = (1 << (23 - head_bits));
        uint32_t kmax_mask = (1 << (23 - head_bits)) - 1;
        uint32_t dim = (1 << head_bits);
        vector<float> inA;
        edge_cases[exp_k] = 0;
        pass_all[exp_k] = true;
        is_monotone[exp_k] = true;

        // We perform the check in batches bc my pc doesn't have enough memory
        for (uint32_t k = 0; k < kmax; k++) {
            if (tool->party == data_party) {
                printf(k_line.c_str(), k, kmax); fflush(stdout);
                inA = vector<float>(dim);
                uint32_t tail = exp | ((k & kmax_mask) << head_bits);
                for (uint32_t i = 0; i < dim; i++) {
                    uint32_t num = tail | i;
                    memcpy((char*)(&(inA[i])), (char*)(&num), sizeof(float));
                }
            }

            // Load floats into a NumSeC array
            F32Array A_nsc = input(tool, data_party, dim, inA.data());

            // Compute the logarithms using MPC
            F32Array log_priv = log(tool, A_nsc);
            F32Array log_pub = output(tool, data_party, log_priv);

            // Verify preciseness of the computed logarithms
            if (tool->party == data_party) {
                vector<float> log_out = get_float32(log_pub);
                bool pass = true;
                for (uint32_t i = 0; i < dim; i++) {
                    double log_true_i = std::log(double(inA[i]));
                    double log_out_i = log_out[i];
                    double log_out_prev = std::nextafter(log_out[i], -INFINITY);
                    double log_out_next = std::nextafter(log_out[i], +INFINITY);
                    log_out_prev = (std::ilogb(log_out_prev) < -126) ?
                        ((log_out[i] > 0) ? 0 : std::ldexp(-1.0, -126)) : log_out_prev;
                    log_out_next = (std::ilogb(log_out_next) < -126) ?
                        ((log_out[i] < 0) ? 0 : std::ldexp(1.0, -126)) : log_out_next;
                    // Check preciseness
                    if (exp_k == 0 && log_out[i] == -INFINITY) {
                    } else if (exp_k == 255 && (log_out[i] == std::log(inA[i]) ||
                        (std::isnan(log_out[i]) && std::isnan(std::log(inA[i]))))) {
                    } else if (log_out_i == log_true_i) {
                        edge_cases[exp_k]++;
                        printf("\r(k=%d): Edge case at i=%d       \n", k, i);
                        printf(k_line.c_str(), k, kmax); fflush(stdout);
                    } else if (
                        !(log_out_prev < log_true_i && log_true_i < log_out_next)) {
                        pass = false;
                        printf("\r(k=%d): FAILURE at i=%d         \n", k, i);
                        printf("log-true = %.8f*2^%d\t log-out=%.8f*2^%d\t ulp-err = %.3f\n",
                            log_true_i / std::ldexp(1.0, std::ilogb(log_true_i)),
                            std::ilogb(log_true_i),
                            log_out[i] / std::ldexp(1.0, std::ilogb(log_out[i])),
                            std::ilogb(log_out[i]),
                            (std::abs(log_true_i - log_out[i]) /
                            std::ldexp(1.0, std::ilogb(log_true_i))) * (1 << 23));
                        printf(k_line.c_str(), k, kmax); fflush(stdout);
                    }

                    // Check monotonicity
                    if (exp_k != 0 && exp_k != 255) {
                        if ((i == 0 && log_out_last > log_out[i]) ||
                            (i > 0 && log_out[i-1] > log_out[i])) {
                            is_monotone[exp_k] = false;
                            printf("\r(k=%d): Non-monotone at i=%d\n", k, i);
                            printf(k_line.c_str(), k, kmax); fflush(stdout);
                        }
                    }
                }
                log_out_last = log_out[dim-1];
                pass_all[exp_k] &= pass;
            }
        }

        if (tool->party == data_party) {
            printf("\r");
            printf(pass_all[exp_k] ? "ALL PASS" : "FAIL");
            printf("                          \n");
            printf("Edge cases: %d\n", edge_cases[exp_k]);
            printf("Is monotone?: ");
            printf(is_monotone[exp_k] ? "Yes\n" : "No\n");
            fflush(stdout);
        }
    }

    if (tool->party == data_party) {
        printf("\nSUMMARY\n\n");
        for (uint32_t exp_k = exp_start; exp_k < exp_end; exp_k++) {
            printf("EXPONENT = %3d --------------------------\n", exp_k);
            printf("\r");
            printf(pass_all[exp_k] ? "ALL PASS" : "FAIL");
            printf("                          \n");
            printf("Edge cases: %d\n", edge_cases[exp_k]);
            printf("Is monotone?: ");
            printf(is_monotone[exp_k] ? "Yes\n" : "No\n");
            fflush(stdout);
        }
    }
}

void scramble(F32Array &A_nsc, F32Array &B_nsc, int party, int data_party) {
    // Scramble shares
    int sz_A = A_nsc.size, sz_B = B_nsc.size;
    for (int i = 0; i < sz_A; i++) {
        uint32_t bias = gen(re) & bit24_mask;
        A_nsc.m[i] = (party == data_party) ? (A_nsc.m[i] - bias) : bias;
        bias = gen(re) & bit9_mask;
        A_nsc.e[i] = (party == data_party) ? (A_nsc.e[i] - bias) : bias;
        bias = gen(re) & 1;
        A_nsc.s[i] = (party == data_party) ? (A_nsc.s[i] - bias) : bias;
        bias = gen(re) & 1;
        A_nsc.nb[i] = (party == data_party) ? (A_nsc.nb[i] - bias) : bias;
        bias = gen(re) & 1;
        A_nsc.ib[i] = (party == data_party) ? (A_nsc.ib[i] - bias) : bias;
        bias = gen(re) & 1;
        A_nsc.zb[i] = (party == data_party) ? (A_nsc.zb[i] - bias) : bias;
    }
    A_nsc.is_locally_public = false;
    A_nsc.is_secret_share = true;
    for (int i = 0; i < sz_B; i++) {
        uint32_t bias = gen(re) & bit24_mask;
        B_nsc.m[i] = (party == data_party) ? (B_nsc.m[i] - bias) : bias;
        bias = gen(re) & bit9_mask;
        B_nsc.e[i] = (party == data_party) ? (B_nsc.e[i] - bias) : bias;
        bias = gen(re) & 1;
        B_nsc.s[i] = (party == data_party) ? (B_nsc.s[i] - bias) : bias;
        bias = gen(re) & 1;
        B_nsc.nb[i] = (party == data_party) ? (B_nsc.nb[i] - bias) : bias;
        bias = gen(re) & 1;
        B_nsc.ib[i] = (party == data_party) ? (B_nsc.ib[i] - bias) : bias;
        bias = gen(re) & 1;
        B_nsc.zb[i] = (party == data_party) ? (B_nsc.zb[i] - bias) : bias;
    }
    B_nsc.is_locally_public = false;
    B_nsc.is_secret_share = true;
}

bool approx_equal(float x, float y, int ulps) {
    if (!std::isfinite(x) || !std::isfinite(y) || ulps <= 0) {
        return ((std::isnan(x) && std::isnan(y)) || x == y);
    }
    float x_k = x;
    int i = 0;
    while (i < ulps) {
        float x_next = std::nextafter(x_k, y);
        if (x_next == y) return true;
        i += (x_next != x_k); // excludes -0.0 -> +0.0 and +0.0 -> -0.0 movements
    }
    return false;
}

template <typename P, typename F>
bool test_op(NSCtool *tool, int dim1, const vector<float> &A_out, const vector<float> &B_out,
    const F32Array &A_nsc, const F32Array &B_nsc, int party, int op, P&& print_fun_,
    F&& time_fun_, bool include_rOTs = false) {

    if (op == 1) {
        print_fun_("sum   (p%d): %.8e\n", party, round2float(
            double(A_out[ind]) + double(B_out[ind])));
        F32Array add_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &add_priv] {
            add_priv = add(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<float> sum_out = get_float32(output(tool, 0, add_priv));
        print_fun_("sum2  (p%d): %.8e\n", party, sum_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(double(A_out[i]) + double(B_out[i]));
            if (!approx_equal(sum_out[i], val_i, 0)) return false;
        }
    }

    if (op == 2) {
        print_fun_("prod  (p%d): %.8e\n", party, round2float(
            double(A_out[ind]) * double(B_out[ind])));
        F32Array mul_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &mul_priv] {
            mul_priv = mul(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<float> mul_out = get_float32(output(tool, 0, mul_priv));
        print_fun_("prod2 (p%d): %.8e\n", party, mul_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(double(A_out[i]) * double(B_out[i]));
            if (!approx_equal(mul_out[i], val_i, 0)) return false;
        }
    }

    if (op == 3) {
        print_fun_("div   (p%d): %.8e\n", party, round2float(
            double(A_out[ind]) / double(B_out[ind])));
        F32Array div_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &div_priv] {
            div_priv = div(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<float> div_out = get_float32(output(tool, 0, div_priv));
        print_fun_("div2  (p%d): %.8e\n", party, div_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(double(A_out[i]) / double(B_out[i]));
            if (!approx_equal(div_out[i], val_i, 0)) return false;
        }
    }

    if (op == 4) {
        print_fun_("sqrt  (p%d): %.8e\n", party, round2float(std::sqrt(double(A_out[ind]))));
        F32Array sqrt_priv;
        time_fun_(tool, [tool, &A_nsc, &sqrt_priv] {
            sqrt_priv = sqrt(tool, A_nsc); return;}, include_rOTs);
        vector<float> sqrt_out = get_float32(output(tool, 0, sqrt_priv));
        print_fun_("sqrt2 (p%d): %.8e\n", party, sqrt_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(std::sqrt(double(A_out[i])));
            if (!approx_equal(sqrt_out[i], val_i, 0)) return false;
        }
    }

    if (op == 5) {
        print_fun_("sqr   (p%d): %.8e\n", party, round2float(
            double(A_out[ind]) * double(A_out[ind])));
        F32Array sqr_priv;
        time_fun_(tool, [tool, &A_nsc, &sqr_priv] {
            sqr_priv = square(tool, A_nsc); return;}, include_rOTs);
        vector<float> sqr_out = get_float32(output(tool, 0, sqr_priv));
        print_fun_("sqr2  (p%d): %.8e\n", party, sqr_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(double(A_out[i]) * double(A_out[i]));
            if (!approx_equal(sqr_out[i], val_i, 0)) return false;
        }
    }

    if (op == 6) {
        // // Log test
        // std::vector<float> test = {1.2e-38};
        // print_fun_("var   (p%d): %.8e\n", party, test[0]);
        // print_fun_("log   (p%d): %.8e\n", party, std::log(double(test[0])));
        // FPArray test_sec = fp_op->input(data_party, 1, test.data(), m_bits, e_bits, true);
        // FPArray log;
        // time_fun_(fp_op, [fp_math, &log, &test_sec] {
        //     log = fp_math->ln(test_sec);});
        // std::vector<float> log_public = fp_op->output(sci::PUBLIC, log
        //     ).get_native_type<float>();
        // print_fun_("log2  (p%d): %.8e\n", party, log_public[0]);
        double log_true = std::log(double(A_out[ind]));
        print_fun_("log   (p%d): %.8e\n", party, round2float(log_true));
        F32Array log_priv;
        time_fun_(tool, [tool, &A_nsc, &log_priv] {
            log_priv = log(tool, A_nsc); return;}, include_rOTs);
        vector<float> log_out = get_float32(output(tool, 0, log_priv));
        print_fun_("log2  (p%d): %.8e\n", party, log_out[ind]);
        double eps = std::ldexp(double(1), -53);
        double ulp_err = std::ldexp(std::abs((log_out[ind] - log_true) / log_true) + 4*eps, 23);
        if ((!std::isfinite(log_out[ind])) || (!std::isfinite(log_true))) {
            ulp_err = 1e9;
            if (std::isnan(log_out[ind]) && std::isnan(log_true)) {
                ulp_err = 0.0;
            } else if (std::isinf(log_out[ind]) && std::isinf(log_true)) {
                if (std::signbit(log_out[ind]) == std::signbit(log_true)) {
                    ulp_err = 0.0;
                }
            }
        }
        if (log_true == 0) {
            if (log_out[ind] == 0) {
                ulp_err = 0.0;
            } else {
                ulp_err = 1e9;
            }
        }
        // We must have ulp_err <= 0.916 always
        print_fun_("ULP error (p%d): %.4f\t", party, ulp_err);
        print_fun_("Is it no more than 0.916? %c%c", " ", " ");
        if (ulp_err <= 0.916) {
            print_fun_("Yes%c%c\n", " ", " ");
        } else {
            print_fun_("No%c%c\n", " ", " ");
        }
        for (int i = 0; i < dim1; i++) {
            float val_i = round2float(std::log(double(A_out[i])));
            if (!approx_equal(log_out[i], val_i, 1)) return false;
        }
    }

    if (op == 7) {
        print_fun_("lt    (p%d): %d\n", party, A_out[ind] < B_out[ind]);
        BoolArray lt_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &lt_priv] {
            lt_priv = LT(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<uint8_t> lt_out = get_bool(output(tool, 0, lt_priv));
        print_fun_("lt2   (p%d): %d\n", party, lt_out[ind]);
        for (int i = 0; i < dim1; i++) {
            bool val_i = (A_out[i] < B_out[i]);
            if (lt_out[i] != val_i) return false;
        }
    }

    if (op == 8) {
        print_fun_("eq    (p%d): %d\n", party, A_out[ind] == B_out[ind]);
        BoolArray eq_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &eq_priv] {
            eq_priv = EQ(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<uint8_t> eq_out = get_bool(output(tool, 0, eq_priv));
        print_fun_("eq2   (p%d): %d\n", party, eq_out[ind]);
        for (int i = 0; i < dim1; i++) {
            bool val_i = (A_out[i] == B_out[i]);
            if (eq_out[i] != val_i) return false;
        }
    }

    auto float_min = [](float x, float y){
        return (std::isnan(x) || std::isnan(y)) ? NAN : std::min(x, y);
    };
    if (op == 9) {
        print_fun_("min   (p%d): %.8e\n", party, float_min(A_out[ind], B_out[ind]));
        F32Array min_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &min_priv] {
            min_priv = min(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<float> min_out = get_float32(output(tool, 0, min_priv));
        print_fun_("min2  (p%d): %.8e\n", party, min_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = float_min(A_out[i], B_out[i]);
            if (!approx_equal(min_out[i], val_i, 0)) {
                if (party == nsc::BOB) printf("\n%d\t %.8e\t %.8e\t %.8e\t %.8e\n",
                    i, A_out[i], B_out[i], min_out[i], val_i);
                return false;
            }
        }
    }

    auto float_max = [](float x, float y){
        return (std::isnan(x) || std::isnan(y)) ? NAN : std::max(x, y);
    };
    if (op == 10) {
        print_fun_("max   (p%d): %.8e\n", party, float_max(A_out[ind], B_out[ind]));
        F32Array max_priv;
        time_fun_(tool, [tool, &A_nsc, &B_nsc, &max_priv] {
            max_priv = max(tool, A_nsc, B_nsc); return;}, include_rOTs);
        vector<float> max_out = get_float32(output(tool, 0, max_priv));
        print_fun_("max2  (p%d): %.8e\n", party, max_out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = float_max(A_out[i], B_out[i]);
            if (!approx_equal(max_out[i], val_i, 0)) return false;
        }
    }

    if (op == 11) {
        assert(dim1 % 5 == 0 && dim1 > 0);
        std::vector<F32Array> minv_in(5);
        std::vector<float> minv_out_pub(5);
        int step = dim1/5;
        for (int k = 0; k < 5; k++) {
            minv_in[k] = fpmat_subset(A_nsc, dim1, 1, k*step, (k+1)*step, 0, 1);
            minv_out_pub[k] = A_out[k*step];
            for (int i = 1; i < step; i++) {
                minv_out_pub[k] = float_min(minv_out_pub[k], A_out[k*step+i]);
            }
        }
        print_fun_("minv  (p%d): %.8e\n", party, minv_out_pub[1]);
        F32Array minv_priv;
        time_fun_(tool, [tool, &minv_in, &minv_priv] {
            minv_priv = min_in_each(tool, minv_in); return;}, include_rOTs);
        vector<float> minv_out = get_float32(output(tool, 0, minv_priv));
        print_fun_("minv2 (p%d): %.8e\n", party, minv_out[1]);
        for (int k = 0; k < 5; k++) {
            if (!approx_equal(minv_out[k], minv_out_pub[k], 0)) return false;
        }
    }

    if (op == 12) {
        assert(dim1 % 5 == 0 && dim1 > 0);
        std::vector<F32Array> maxv_in(5);
        std::vector<float> maxv_out_pub(5);
        int step = dim1/5;
        for (int k = 0; k < 5; k++) {
            maxv_in[k] = fpmat_subset(A_nsc, dim1, 1, k*step, (k+1)*step, 0, 1);
            maxv_out_pub[k] = A_out[k*step];
            for (int i = 1; i < step; i++) {
                maxv_out_pub[k] = float_max(maxv_out_pub[k], A_out[k*step+i]);
            }
        }
        print_fun_("maxv  (p%d): %.8e\n", party, maxv_out_pub[1]);
        F32Array maxv_priv;
        time_fun_(tool, [tool, &maxv_in, &maxv_priv] {
            maxv_priv = max_in_each(tool, maxv_in); return;}, include_rOTs);
        vector<float> maxv_out = get_float32(output(tool, 0, maxv_priv));
        print_fun_("maxv2 (p%d): %.8e\n", party, maxv_out[1]);
        for (int k = 0; k < 5; k++) {
            if (!approx_equal(maxv_out[k], maxv_out_pub[k], 0)) return false;
        }
    }

    if (op == 13) {
        print_fun_("relu  (p%d): %.8e\n", party, float_max(A_out[ind], float(0.0)));
        F32Array out_priv;
        time_fun_(tool, [tool, &A_nsc, &out_priv] {
            out_priv = relu(tool, A_nsc); return;}, include_rOTs);
        vector<float> out = get_float32(output(tool, 0, out_priv));
        print_fun_("relu2 (p%d): %.8e\n", party, out[ind]);
        for (int i = 0; i < dim1; i++) {
            float val_i = float_max(A_out[i], float(0.0));
            if (!approx_equal(out[i], val_i, 1)) return false;
        }
    }

    if (op == 14) {
        assert(dim1 % 5 == 0 && dim1 > 0);
        std::vector<F32Array> v_in(5);
        std::vector<float> v_out_pub(5);
        int step = dim1/5;
        for (int k = 0; k < 5; k++) {
            v_in[k] = fpmat_subset(A_nsc, dim1, 1, k*step, (k+1)*step, 0, 1);
            double v_out_pub_k = A_out[k*step];
            for (int i = 1; i < step; i++) {
                v_out_pub_k += A_out[k*step+i];
            }
            v_out_pub[k] = round2float(v_out_pub_k);
        }
        print_fun_("sumv  (p%d): %.8e\n", party, v_out_pub[1]);
        F32Array v_out_priv;
        time_fun_(tool, [tool, &v_in, &v_out_priv] {
            v_out_priv = sum_in_each(tool, v_in); return;}, include_rOTs);
        vector<float> v_out = get_float32(output(tool, 0, v_out_priv));
        print_fun_("sumv2 (p%d): %.8e\n", party, v_out[1]);
        return false; // no proper correctness test yet
    }

    if (op == 15) {
        assert(dim1 % 5 == 0 && dim1 > 0);
        std::vector<F32Array> Av_in(5), Bv_in(5);
        std::vector<float> v_out_pub(5);
        int step = dim1/5;
        for (int k = 0; k < 5; k++) {
            Av_in[k] = fpmat_subset(A_nsc, dim1, 1, k*step, (k+1)*step, 0, 1);
            Bv_in[k] = fpmat_subset(B_nsc, dim1, 1, k*step, (k+1)*step, 0, 1);
            v_out_pub[k] = A_out[k*step] * B_out[k*step];
            for (int i = 1; i < step; i++) {
                v_out_pub[k] = v_out_pub[k] + A_out[k*step+i] * B_out[k*step+i];
            }
        }
        print_fun_("dot   (p%d): %.8e\n", party, v_out_pub[1]);
        F32Array v_out_priv;
        time_fun_(tool, [tool, &Av_in, &Bv_in, &v_out_priv] {
            v_out_priv = dot_product(tool, Av_in, Bv_in); return;}, include_rOTs);
        vector<float> v_out = get_float32(output(tool, 0, v_out_priv));
        print_fun_("dot2  (p%d): %.8e\n", party, v_out[1]);
        return false; // no proper correctness test yet
    }

    return true;
}

const std::vector<std::string> op_str_list = {"sum  ", "prod ", "div  ", "sqrt ", "sqr  ",
    "log  ", "lt   ", "eq   ", "min  ", "max  ", "minv ", "maxv ", "relu ", "sumv ", "dot  "};
template <typename P, typename F>
bool fulltest_op(NSCtool *tool, int dim1, int party, int data_party, int op,
    P&& print_fun_, F&& time_fun_, bool include_rOTs = false) {

    if (party == nsc::BOB) printf("testing %s(op=%d):\n", op_str_list[op-1].c_str(), op);
    vector<float> inA(dim1), inB(dim1);
    bool is_success = true;

    for (int i = 0; i < dim1; i++) {
        if (party == nsc::BOB) {
            printf("\r%d/%d (seed = %10u)", i, dim1, seed);
            fflush(stdout);
        }

        // Seed for random number generation
        re.seed(seed);
        fill_vectors(inA, inB);

        F32Array A_nsc = input(tool, data_party, dim1, inA.data());
        F32Array B_nsc = input(tool, data_party, dim1, inB.data());
        print_fun_("Atrue (p%d): %.8e\n", party, inA[ind]);
        print_fun_("Btrue (p%d): %.8e\n", party, inB[ind]);

        scramble(A_nsc, B_nsc, party, data_party);

        vector<float> A_out = get_float32(output(tool, 1-data_party, A_nsc));
        vector<float> B_out = get_float32(output(tool, 1-data_party, B_nsc));
        print_fun_("A     (p%d): %.8e\n", party, A_out[ind]);
        print_fun_("B     (p%d): %.8e\n", party, B_out[ind]);

        // Do one test with a 100-element vector
        is_success = test_op(tool, 100, A_out, B_out, A_nsc, B_nsc, party, op,
            print_fun_, time_fun_);

        // Generate another seed
        seed = gen(re);

        if (!is_success) break;
    }

    if (party == nsc::BOB) {
        if (is_success) {
            printf("\r%d/%d                    \nSUCCESS\n\n", dim1, dim1);
        } else {
            printf("\nFAILURE\n\n");
        }
    }

    return is_success;
}

int main(int argc, char **argv) {
    ArgMapping amap;
    amap.arg("r", party, "Role of party: ALICE = 1; BOB = 2");
    amap.arg("p", port, "Port Number");
    amap.arg("ip", address, "IP Address of server (ALICE)");
    amap.arg("s", seed, "RNG seed");
    amap.arg("sz", dim1, "Batch size");
    amap.arg("op", operation, "Operation");

    amap.parse(argc, argv);

    uint64_t q_size = 150*dim1;
    // uint64_t q_size = 1;
    int data_party = nsc::ALICE;

    // NSCtool *tool = new nsc::NSCtool(party, address, port, q_size);
    NSCtool *tool = new nsc::NSCtool(party, address, port);

    if (seed == 0) {
        // Generate a new seed internally
        if (tool->is_sender[0][0]) {
            // local party generates a new seed and sends it
            std::random_device r;
            seed = r();
            tool->iopack[0][0]->send_data(&seed, sizeof(unsigned));
        } else {
            // Local party receives a new seed
            tool->iopack[0][0]->recv_data(&seed, sizeof(unsigned));
        }
        re.seed(seed);
    }

    if (operation == -1) {
        check_log(tool, data_party);
        delete tool; return 0;
    }

    // auto print_fun_ = printf;
    auto print_fun_ = [](auto str, auto x1, auto x2){};
    // auto time_fun_ = time_fun;
    auto time_fun_ = [](auto tool, auto f, auto x){f(); return;};

    if (operation == 0) {
        // sumv ad dot can suffer from catastrophic cancellation, so there is no simple way to
        // check correctness in an input-independent manner. Thus we skip these operations.
        for (int i = 1; i <= 13; i++) {
            if (!fulltest_op(tool, dim1, party, data_party, i, print_fun_, time_fun_)) break;
        }
    } else {
        fulltest_op(tool, dim1, party, data_party, operation, print_fun_, time_fun_);
    }
    fflush(stdout);

    delete tool;

    return 0;
}
