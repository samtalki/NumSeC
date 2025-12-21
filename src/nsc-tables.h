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

#ifndef NSC_TABLES__
#define NSC_TABLES__

#include <limits>
#include <cstdint>
#include <vector>
#include <cmath>

// We require IEE574 standard for doubles!
static_assert(std::numeric_limits<double>::is_iec559);
// We require 'double' and 'uint64_t' to have the same size and alignment
static_assert(sizeof(double) == sizeof(uint64_t));
static_assert(alignof(double) == alignof(uint64_t));
// We require 'double' to have 53 mantissa bits (only 52 of those are explicitly stored)
static_assert(std::numeric_limits<double>::radix == 2);
static_assert(std::numeric_limits<double>::digits == 53);

class NSCtables {
public:
    // Look-up tables
    std::vector<uint8_t> or_table;
    std::vector<uint64_t> or_table_64;
    std::vector<uint8_t> and_table;
    std::vector<uint64_t> limit_pn31_table;
    std::vector<std::vector<uint64_t>> carry_ext_tables;
    std::vector<std::vector<uint8_t>> possible_carries_tables;
    std::vector<std::vector<uint64_t>> carry_bit_tables;
    std::vector<std::vector<uint8_t>> zero_and_carry_tables;
    std::vector<std::vector<uint64_t>> final_carry_bit_tables;
    std::vector<std::vector<uint64_t>> block_carry_bit_tables;
    std::vector<uint64_t> msbet1_public_table; // 8-bit input
    std::vector<std::vector<std::vector<uint64_t>>> msbet1_tables;
    std::vector<std::vector<std::vector<uint64_t>>> msbet1_final_tables;
    std::vector<uint64_t> identity_table;
    std::vector<uint8_t> is_zero_table;
    std::vector<std::vector<uint8_t>> ash_is_zero_or_255_tables;
    std::vector<uint8_t> eq_0_127_b8_carry_table;
    std::vector<uint64_t> inv_table;
    std::vector<uint64_t> approx_inv_table;
    std::vector<uint64_t> invp_3d2_table;
    std::vector<uint8_t> sqrt_nan_table;
    std::vector<uint8_t> add_flags_table;
    std::vector<uint8_t> mul_flags_table;
    std::vector<uint8_t> div_flags_table;
    std::vector<uint8_t> op_exp_flags_table;
    std::vector<uint64_t> log_b10_table;
    std::vector<uint64_t> log_b11_table;
    std::vector<uint64_t> log_f0_table;
    std::vector<uint8_t> log_sign_table;
    std::vector<uint8_t> log_flags_table;
    std::vector<uint8_t> lt_process_flags_table;
    std::vector<uint8_t> lt_nonan_table;
    std::vector<uint8_t> eq_process_flags_table;
    std::vector<uint8_t> eq_nonan_table;

    NSCtables() {
        // Build function tables
        this->set_logic_tables();
        this->set_limit_31_tables();
        this->set_carry_ext_tables();
        this->set_carry_bit_tables();
        this->set_final_carry_bit_tables();
        this->set_msbet1_tables();
        this->set_identity_tables();
        this->set_is_zero_tables();
        this->set_inv_tables();
        this->set_sqrt_tables();
        this->set_add_flags_tables();
        this->set_mul_div_flags_tables();
        this->set_exp_flags_tables();
        this->set_log_tables();
        this->set_comp_tables();
    }

    ~NSCtables() {}

    void set_logic_tables();

    void set_limit_31_tables();

    void set_carry_ext_tables();

    void set_carry_bit_tables();

    void set_final_carry_bit_tables();

    void set_msbet1_tables();

    void set_identity_tables();

    void set_is_zero_tables();

    void set_inv_tables();

    void set_sqrt_tables();

    void set_add_flags_tables();

    void set_mul_div_flags_tables();

    void set_exp_flags_tables();

    void set_log_tables();

    void set_comp_tables();
};

#endif // NSC_TABLES__