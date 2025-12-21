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

#include "nsc-tables.h"

void NSCtables::set_logic_tables() {
    // input-output table of the "logical-or" function f(x,y), where x and y are 8-bit shares of
    // z. The output is 1 is any of the 8 bits of z is 1, otherwise the output is 0.
    // Notice that this table can be used to compute the OR of smaller bitwords.
    uint64_t ijmax = (1 << 8);
    this->or_table = std::vector<uint8_t>(ijmax);
    this->or_table_64 = std::vector<uint64_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        this->or_table[i] = (i == 0) ? 0 : 1;
        this->or_table_64[i] = this->or_table[i];
    }

    // input-output table of the "logical-and" function f(x,y), where x and y are 2-bit shares of
    // z. The output is 0 is any of the 8 bits of z is 0, otherwise the output is 1.
    // Notice that the AND table *cannot* be used to compute the AND of smaller bitwords.
    ijmax = (1 << 2);
    this->and_table = std::vector<uint8_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        this->and_table[i] = (i == (ijmax-1)) ? 1 : 0;
    }
}

void NSCtables::set_limit_31_tables() {
    // input-output table of the "limit-p31" function, defined as f(x,y) = min(z,31), where
    // x and y are additive shares of z and z>=0. The output uses 5 bits. We also compute
    // the table of the analogous "limit-n31" function, defined as g(x,y) = min(-z,31),
    // where x and y are additive shares of z and z<=0. We assume that negative numbers are
    // represented as complements, i.e.: z is represented as (256 - |z|) mod 256 because we
    // have 8 input bits. The "limit-pn31" function  concatenates both results in a 10-bit
    // output as (min(-z,31) << 5) | min(z,31).
    uint16_t ijmax = (1 << 8);
    uint16_t in_mask = (1 << 8) - 1; // 8 bits for input
    uint16_t mag_max = 31;
    this->limit_pn31_table = std::vector<uint64_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint16_t p_mag = (i > mag_max) ? mag_max : i;
        uint16_t n_mag = (-i) & in_mask;
        n_mag = (n_mag > mag_max) ? mag_max : n_mag;
        this->limit_pn31_table[i] = (n_mag << 5) | p_mag;
    }
}

void NSCtables::set_carry_ext_tables() {
    // input-output table of the "carry_ext" function f(x,y), where x and y are 1-bit shares
    // that together with the input carry bit must sum to a known value in the first bit. This
    // invariant allows us to compute the output carry bit, which is the second bit of the sum.
    // If the first bit must sum to 1, then the carry bit equals 1 iff x=y=1. If the first bit
    // sums to 0, then then the carry bit equals 0 iff x=y=0. We return the negative of the carry
    // bit in a finite field of b bits. We compute the case b=64. Other cases are trivially
    // obtained by truncating the tables's output bits.
    uint64_t ijmax = (1 << (1+1)); // 1 extra bit for the carry
    uint64_t bit1_mask = 1;
    this->carry_ext_tables = {std::vector<uint64_t>(ijmax), std::vector<uint64_t>(ijmax)};
    for (uint64_t i = 0; i < ijmax; i++) {
        this->carry_ext_tables[0][i] = -(((i >> 1) & bit1_mask) | (i & bit1_mask));
        this->carry_ext_tables[1][i] = -((i >> 1) & bit1_mask);
    }
}

void NSCtables::set_carry_bit_tables() {
    // input-output table of the "carry_bit" function f(x,y), where x and y are b-bit shares
    // and the 1-bit output is simply (x+y)>>b. In the second bit we also return (x+y+1)>>b,
    // for the cases where we have an input carry bit. We also compute a table with only the
    // first bit, corresponding to (x+y)>>b. We compute the cases b=1,...,8.
    std::vector<uint8_t> b_list = {1, 2, 3, 4, 5, 6, 7, 8};
    this->possible_carries_tables = std::vector<std::vector<uint8_t>>(8);
    this->carry_bit_tables = std::vector<std::vector<uint64_t>>(8);
    int kmax = b_list.size();
    for (int k = 0; k < kmax; k++) {
        uint8_t b = b_list[k];
        uint64_t ijmax = (1 << (b+1)); // 1 extra bit for the carry
        this->possible_carries_tables[b-1] = std::vector<uint8_t>(ijmax);
        this->carry_bit_tables[b-1] = std::vector<uint64_t>(ijmax);
        for (uint64_t i = 0; i < ijmax; i++) {
            this->carry_bit_tables[b-1][i] = ((i >> b) & 1);
            this->possible_carries_tables[b-1][i] =
                ((((i + 1) >> b) & 1) << 1) | this->carry_bit_tables[b-1][i];
        }
    }

    // input-output table of the "carry_and_zero" function f(x,y), where x and y are b-bit
    // shares. The output has 2 bits. The first bit is simply (x+y)>>b. The second bit is 1 if
    // (x+y) = 0 (mod 2^b), and 0 otherwise. We compute the cases b=1,...,8.
    b_list = {1, 2, 3, 4, 5, 6, 7, 8};
    this->zero_and_carry_tables = std::vector<std::vector<uint8_t>>(8);
    kmax = b_list.size();
    for (int k = 0; k < kmax; k++) {
        uint8_t b = b_list[k];
        uint64_t ijmax = (1 << (b+1)); // 1 extra bit for the carry
        uint64_t in_mask = (1 << b) - 1;
        this->zero_and_carry_tables[b-1] = std::vector<uint8_t>(ijmax);
        for (uint64_t i = 0; i < ijmax; i++) {
            this->zero_and_carry_tables[b-1][i] = (((i >> b) & 1) << 1) | ((i & in_mask) == 0);
        }
    }
}

void NSCtables::set_final_carry_bit_tables() {
    // input-output table of the "final_carry_bit" function f(x,y), where x and y are
    // (2b-1)-bit xor-shares obtained from the "carry_bit" function. The first bit
    // corresponds to the carry out of the first block, the following 2 bits correspond to
    // the two possible carry outputs of the second block, and so on. The output is the
    // correct carry output of each block, in reverse order. We also provide a table for
    // the final carry only. We compute the cases b=1 to b=4.
    std::vector<uint8_t> b_list = {1, 2, 3, 4};
    this->block_carry_bit_tables = std::vector<std::vector<uint64_t>>(4);
    this->final_carry_bit_tables = std::vector<std::vector<uint64_t>>(4);
    int mmax = b_list.size();
    for (int m = 0; m < mmax; m++) {
        uint8_t b = b_list[m];
        uint64_t ijmax = (1 << (2*b-1));
        this->block_carry_bit_tables[b-1] = std::vector<uint64_t>(ijmax);
        this->final_carry_bit_tables[b-1] = std::vector<uint64_t>(ijmax);
        for (uint64_t i = 0; i < ijmax; i++) {
            uint64_t input = i;
            uint64_t carry_k = (input & 1);
            this->block_carry_bit_tables[b-1][i] = carry_k;
            input >>= 1;
            for (uint8_t k = 1; k < b; k++) {
                this->block_carry_bit_tables[b-1][i] <<= 1;
                carry_k = (carry_k == 0) ? (input & 1) : ((input >> 1) & 1);
                this->block_carry_bit_tables[b-1][i] |= carry_k;
                input >>= 2;
            }
            this->final_carry_bit_tables[b-1][i] = carry_k;
        }
    }
}

void NSCtables::set_msbet1_tables() {
    // input-output table of the "msbet1" function f(x,y), where x and y are b-bit additive
    // shares. The output contains on the 1-indexed position of the MSB equal to 1, or zero
    // if the input is zero. The output also includes a flag indicating whether the input
    // is zero or not, and the output carry of the input shares. Output for when there is
    // an input carry is also provided. The output uses 5 bits for the MSBET1 position. We
    // Compute the tables for 4 possible blocks of 7 bits each. We also compute a table for
    // the last block that doesn't return the possible carries, saving 2 bits. We compute the
    // cases b=6,7,8. We also compute tables for MSBET1+k for different values of k. So far we
    // have the cases k=21 for the last block and k=0,7,14 for the other blocks.

    // First we compute the "msbet1" function for a public 8-bit input
    this->msbet1_public_table = std::vector<uint64_t>(1 << 8);
    this->msbet1_public_table[0] = 0;
    int c = 1;
    for (uint64_t i = 0; i < 8; i++) {
        c <<= 1;
        for (uint64_t j = (c>>1); j < c; j++) {
            this->msbet1_public_table[j] = i + 1;
        }
    }

    // Compute the MSBET1 tables
    uint64_t msbet1_mask = (1 << 5) - 1;
    std::vector<uint8_t> k_list = {0, 7, 8, 14, 16, 21, 24};
    std::vector<uint8_t> b_list = {6, 7, 8};
    int nmax = k_list.size();
    int mmax = b_list.size();
    this->msbet1_tables = std::vector<std::vector<std::vector<uint64_t>>>(24+1);
    this->msbet1_final_tables = std::vector<std::vector<std::vector<uint64_t>>>(24+1);
    for (int n = 0; n < nmax; n++) {
        uint8_t k = k_list[n];
        this->msbet1_tables[k] = std::vector<std::vector<uint64_t>>(8);
        this->msbet1_final_tables[k] = std::vector<std::vector<uint64_t>>(8);
        for (int m = 0; m < mmax; m++) {
            uint8_t b = b_list[m];
            uint64_t ijmax = (1 << (b+1));
            uint64_t in_mask = (1 << b) - 1; // b=7 bits for input
            this->msbet1_tables[k][b-1] = std::vector<uint64_t>(ijmax);
            this->msbet1_final_tables[k][b-1] = std::vector<uint64_t>(ijmax);
            for (uint64_t i = 0; i < ijmax; i++) {
                // MSBET1 with no input carry
                uint64_t input = i & in_mask;
                uint64_t exist_flag_nic = (input != 0) & 1;
                uint64_t msbet1_nic = (this->msbet1_public_table[input] + k) & msbet1_mask;
                uint64_t out_carry_nic = (i >> b) & 1;
                // MSBET1 with input carry set
                input = (i + 1) & in_mask;
                uint64_t exist_flag_ics = (input != 0) & 1;
                uint64_t msbet1_ics = (this->msbet1_public_table[input] + k) & msbet1_mask;
                uint64_t out_carry_ics = ((i + 1) >> b) & 1;
                // Concatenate and save output bits
                this->msbet1_tables[k][b-1][i] = (out_carry_ics << 13) |
                    (exist_flag_ics << 12) | (msbet1_ics << 7) | (out_carry_nic << 6) |
                    (exist_flag_nic << 5) | msbet1_nic;
                // The final MSBET1 is special because we don't need to output the possible
                // carries.
                this->msbet1_final_tables[k][b-1][i] = (exist_flag_ics << 11) |
                    (msbet1_ics << 6) | (exist_flag_nic << 5) | msbet1_nic;
            }
        }
    }

    // // The final MSBET1 is special because we don't need to output the possible carries. Also,
    // // the input block may have less than b bits and the MSBET1 will still be correct. Thus,
    // // we only need to compute tables for the b=8 case.
    // k_list = {21, 24};
    // nmax = k_list.size();
    // uint8_t b = 8;
    // uint64_t ijmax = (1 << b);
    // uint64_t in_mask = (1 << b) - 1;
    // this->msbet1_final_tables = std::vector<std::vector<uint64_t>>(24+1);
    // for (int n = 0; n < nmax; n++) {
    //     uint8_t k = k_list[n];
    //     this->msbet1_final_tables[k] = std::vector<uint64_t>(ijmax);
    //     for (uint64_t i = 0; i < ijmax; i++) {
    //         // MSBET1 with no input carry
    //         uint64_t input = i & in_mask;
    //         uint64_t exist_flag_nic = (input != 0) & 1;
    //         uint64_t msbet1_nic = (this->msbet1_public_table[input] + k) & msbet1_mask;
    //         // MSBET1 with input carry set
    //         input = (i + 1) & in_mask;
    //         uint64_t exist_flag_ics = (input != 0) & 1;
    //         uint64_t msbet1_ics = (this->msbet1_public_table[input] + k) & msbet1_mask;
    //         // Concatenate and save output bits
    //         this->msbet1_final_tables[k][i] = (exist_flag_ics << 11) | (msbet1_ics << 6) |
    //             (exist_flag_nic << 5) | msbet1_nic;
    //     }
    // }
}

void NSCtables::set_identity_tables() {
    // input-output table of the "identity" function f(x,y), where x and y are 8-bit shares
    uint64_t ijmax = (1 << 8);
    this->identity_table = std::vector<uint64_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        this->identity_table[i] = i;
    }
}

void NSCtables::set_is_zero_tables() {
    // input-output table of the "is_zero" function f(x,y), where x and y are 3-bit XOR
    // shares of the Nan, Inf and zero flags of a floating point number a, in that order.
    // The output is a 1-bit flag indicating whether the associated number is zero or not.
    uint64_t ijmax = (1 << 3);
    uint64_t in_mask = (1 << 3) - 1; // 3 bits for input
    this->is_zero_table = std::vector<uint8_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        uint8_t input = i & in_mask;
        uint8_t a_nb = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t a_zb = input & 1;
        this->is_zero_table[i] = 0;
        if (a_nb == 0 && a_ib == 0) {
            // The zero flag is ignored if either the Inf or the NaN flags are on.
            // Otherwise, the zero flag denotes whether the number is zero or not.
            this->is_zero_table[i] = a_zb;
        }
    }
    // Next table corresponds the "is_zero_or_255" function f(x,y), where x and y are b-bit
    // additive shares. The output is a 2-bit flag, where the first bit indicates whether the
    // associated bitstring is zero or not. Similarly the second bit indicates wheter the
    // associated bitstring is 255 or not. We compute the case b=8.
    std::vector<uint8_t> b_list = {8};
    this->ash_is_zero_or_255_tables = std::vector<std::vector<uint8_t>>(8);
    int mmax = b_list.size();
    for (int m = 0; m < mmax; m++) {
        uint8_t b = b_list[m];
        ijmax = (1 << b);
        in_mask = (1 << b) - 1; // b bits for input
        this->ash_is_zero_or_255_tables[b-1] = std::vector<uint8_t>(ijmax);
        for (uint64_t i = 0; i < ijmax; i++) {
            uint8_t input = i & in_mask;
            this->ash_is_zero_or_255_tables[b-1][i] = ((input == 255) << 1) | (input == 0);
        }
    }
    // Next table corresponds the "eq_0_127_b8_carry" function f(x,y), where x and y are 8-bit
    // additive shares. The output is a 4-bit flag, where the first bit indicates whether the
    // associated bitstring is zero (mod 128) or not. Similarly the second bit indicates whether
    // the associated bitstring is -1 (mod 128) or not. The third bit is the last (8th) bit of
    // the bitstring (that is, ((x+y)>>7)&1). The fourth bit is the carry of the additive
    // shares, which is simply (x+y)>>8.
    ijmax = (1 << (8+1)); // 1 extra bit for the carry
    uint64_t bit7_mask = (1 << 7) - 1;
    this->eq_0_127_b8_carry_table = std::vector<uint8_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        this->eq_0_127_b8_carry_table[i] = (((i >> 8) & 1) << 3) | (((i >> 7) & 1) << 2) |
            ((((i+1) & bit7_mask) == 0) << 1) | ((i & bit7_mask) == 0);
    }
}

void NSCtables::set_inv_tables() {
    // input-output table of the "inv" function f(x,y), where x and y are 9-bit shares of
    // the non-negative integer z<2^9.
    // We return the value w = floor(2^(9+30)/(2^9 + z)) - 1, which satisfies 2^29 <= w < 2^30.
    // Thus we only need 30 bits to store w, and the most significant bit is always 1 (we store
    // it explicitly to simiplify other operations using the output). Notice that the error of
    // approximating 1/(1 + z*2^-9) as (w+1)*2^-30 is always non-positive and less than 2^-30
    // in magnitude.
    uint8_t b = 9; // input bits
    uint64_t ijmax = (1 << b);
    uint8_t w_bits = 30;
    uint64_t w_mask = (uint64_t(1) << w_bits) - 1;
    this->inv_table = std::vector<uint64_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        uint64_t D = (uint64_t(1) << b) + i;
        uint64_t w = ((uint64_t(1) << (b + w_bits)) / D) - 1;
        this->inv_table[i] = w & w_mask;
    }

    // input-output table of the 'approx_inv' function f(x,y), where x and y are 8-bit additive
    // shares of the uint z < 2^8.
    // The function returns a 9-bit uint b10 < 2^9 such that
    // 2^17 <= (b10 + 1) * (2^8 + z) < 2^17 * (1 + 2^-8), or equivalently
    // 2^17/(2^8 + z) - 1 <= b10 < 2^17/(2^8 + z) - 1 + 2^9/(2^8 + z).
    // It can be shown that we can choose b10 = ceil(2^17/(2^8 + z)) - 1. Notice that
    // b10(z=2^8-1) = 256 and b10(z=0) = 511 = 2^9-1, so there is no under/overflow.
    // Also, notice that b10 >= ceil(2^17/(2^8 + 2^8 - 1)) - 1 = 256 = 2^8, sothe 9th bit of b10
    // is always 1.
    ijmax = (1 << 8);
    uint64_t b10_mask = (uint64_t(1) << 9) - 1;
    this->approx_inv_table = std::vector<uint64_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        uint64_t input = i;
        uint64_t num = (1 << 17);
        uint64_t den = (1 << 8) + input;
        uint64_t b10 = num / den - 1;
        b10 += ((num % den) == 0) ? 0 : 1;
        approx_inv_table[i] = (b10 & b10_mask);
    }
}

void NSCtables::set_sqrt_tables() {
    // input-output table of the "invp_3d2" function f(x,y), where x and y are 8-bit shares of
    // the non-negative integer z<2^8.
    // We return the value w = floor(2^28 * 2^12/(2^8 + z)^(3/2)) - 1, which satisfies
    // w < 2^28. Thus if we use 28+1 bits to store w, the most significant bit will always be 0
    // (we store it explicitly to simiplify other operations using the output). Notice that the
    // error of approximating 1/(1 + z*2^-8)^(3/2) as (w+1)*2^-28 is always non-positive and less
    // than 2^-28 in magnitude.
    uint8_t b = 8; // input bits
    uint64_t ijmax = (1 << b);
    uint8_t w_bits = 28;
    uint64_t w_mask = (uint64_t(1) << w_bits) - 1;
    this->invp_3d2_table = std::vector<uint64_t>(ijmax);
    for (uint64_t i = 0; i < ijmax; i++) {
        uint64_t D = (uint64_t(1) << b) + i;
        D *= D*D;
        // To compute the function correctly we require 'double' to be the standard IEEE754
        // double precision format.
        double w = std::sqrt((uint64_t(1) << (3*b)) / double(D));
        uint64_t w_int = std::floor((uint64_t(1) << w_bits) * w);
        w_int--;
        this->invp_3d2_table[i] = w_int & w_mask;
    }

    // input-output table of the function f(x,y), where x and y are 4-bit XOR shares
    // containing flag information related to the the operation sqrt(a). The meaning of
    // each bit is the following:
    // 1. Sign bit of a
    // 2. NaN flag of a
    // 3. Inf flag of a
    // 3. Zero flag of a
    // The function f(x,y) returns one bit: the correct NaN flag of sqrt(a).
    ijmax = (1 << 4);
    this->sqrt_nan_table = std::vector<uint8_t>(ijmax);
    for (uint8_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_s = input & 1;
        input >>= 1;
        uint8_t a_nb = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t a_zb = input & 1;
        uint8_t ret_nb = 0;
        if (a_nb == 1) {
            // If a is NaN, then the result is NaN too.
            ret_nb = 1;
        } else if (a_ib == 1) {
            // If a is -Inf then the result is NaN. If a is Inf then the result is Inf instead
            // of NaN.
            ret_nb = a_s;
        } else if (a_zb == 0 && a_s == 1) {
            // If a is a finite, non-zero negative number, then the result is NaN
            ret_nb = 1;
        }
        this->sqrt_nan_table[i] = ret_nb;
    }
}

void NSCtables::set_add_flags_tables() {
    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to the sum/subtraction a +- b. The meaning of
    // each bit is the following:
    // 1. Sign bit of a
    // 2. NaN flag of a
    // 3. Inf flag of a
    // 4. Sign bit of b
    // 5. NaN flag of b
    // 6. Inf flag of b
    // The function f(x,y) returns three bits: the sign bit of a +- b, the correct NaN flag of
    // a +- b, and a flag indicating that a +- b is Inf due to either a or b being Inf, in that
    // order.
    uint8_t ijmax = (1 << 6);
    this->add_flags_table = std::vector<uint8_t>(ijmax);
    for (uint8_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_s = input & 1;
        input >>= 1;
        uint8_t a_nb = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t b_s = input & 1;
        input >>= 1;
        uint8_t b_nb = input & 1;
        input >>= 1;
        uint8_t b_ib = input & 1;
        uint8_t ret_s = 0, ret_nb = 0, ret_ib = 0;
        if (a_nb == 1 || b_nb == 1 || ((a_ib == 1 && b_ib == 1) && (a_s != b_s))) {
            // If a or b is NaN, then the result is NaN too. Also, if we have an
            // Inf - Inf situation then the result is NaN too. In this case the sign doesn't
            // matter.
            ret_nb = 1;
        } else if (a_ib == 1) {
            // If a is an Inf then the result is an Inf with the same sign
            // (NaNs excluded).
            ret_ib = 1;
            ret_s = a_s;
        } else if (b_ib == 1) {
            // If b is an Inf then the result is an Inf with the same sign
            // (NaNs excluded).
            ret_ib = 1;
            ret_s = b_s;
        } else {
            // The result is a finite number (excluding overflows), so we set the sign of the
            // result as the sign of a, which is always larger than b when all flags are off.
            // If the zero flag is on then the sign bit of the result, as computed here, may be
            // wrong. However, that's not a problem. This is because when zero flag of one
            // number is on, then the addition function will make the result equal to the other
            // number, thus ignoring the sign bit computed here. We also remark that the sign
            // bit as computed here is correct in the case of overflow (because then a and b
            // have the same sign) or underflow (because then the sign doesn't matter).
            ret_s = a_s;
        }
        this->add_flags_table[i] = (ret_ib << 2) | (ret_nb << 1) | ret_s;
    }
}

void NSCtables::set_mul_div_flags_tables() {
    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to the multiplication/division a */ b. The meaning of
    // each bit is the following:
    // 1. Zero bit of a
    // 2. NaN flag of a
    // 3. Inf flag of a
    // 4. Zero bit of b
    // 5. NaN flag of b
    // 6. Inf flag of b
    // 7. Stored sign bit of b (only used by division)
    // The function f(x,y) returns three bits: a flag indicating that a */ b is zero due to
    // either a being zero or b being zero (for mult.) or Inf (for div.), the correct NaN flag
    // of a */ b, and a flag indicating that a */ b is Inf due to either a being Inf or b being
    // Inf (for mult.), in that order.
    // For division, f(x,y) also returns a 4th bit at the end: the correct sign bit of b (if b
    // is not NaN). This is necessary because zeros are assumed to have positive sign in this
    // library, regardless of the value stored in the sign bit.
    uint8_t ijmax = (1 << 7);
    this->mul_flags_table = std::vector<uint8_t>(ijmax);
    this->div_flags_table = std::vector<uint8_t>(ijmax);
    for (uint8_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_zb = input & 1;
        input >>= 1;
        uint8_t a_nb = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t b_zb = input & 1;
        input >>= 1;
        uint8_t b_nb = input & 1;
        input >>= 1;
        uint8_t b_ib = input & 1;
        input >>= 1;
        uint8_t b_s = input & 1;
        uint8_t mul_zb = 0, mul_nb = 0, mul_ib = 0;
        uint8_t div_zb = 0, div_nb = 0, div_ib = 0;
        if (a_nb == 1 || b_nb == 1) {
            // If a or b is NaN, then the multiplication/division is NaN too.
            mul_nb = 1;
            div_nb = 1;
        } else {
            // Multiplication cases
            if (a_ib == 1 && b_ib == 1) {
                // An Inf*Inf product is Inf
                mul_ib = 1;
            } else if ((a_ib == 1 && b_zb == 1) || (a_zb == 1 && b_ib == 1)) {
                // An Inf*0 or 0*Inf product is NaN
                mul_nb = 1;
            } else if (a_ib == 1 || b_ib == 1) {
                // A product of the form x*Inf or Inf*x for finite non-zero x is Inf
                mul_ib = 1;
            } else if (a_zb == 1 || b_zb == 1) {
                // A product of the form x*0 or 0*x for finite x is zero
                mul_zb = 1;
            }
            // Division cases
            if (a_ib == 1 && b_ib == 1) {
                // An Inf/Inf division is NaN
                div_nb = 1;
            } else if (a_ib == 1) {
                // A division of the form Inf/x for finite x is Inf
                div_ib = 1;
            } else if (b_ib == 1) {
                // A division of the form x/Inf for finite x is zero
                div_zb = 1;
            } else if (a_zb == 1 && b_zb == 1) {
                // An 0/0 division is NaN
                div_nb = 1;
            } else if (a_zb == 1) {
                // A division of the form 0/x for finite non-zero x is zero
                div_zb = 1;
            } else if (b_zb == 1) {
                // A division of the form x/0 for finite non-zero x is Inf
                div_ib = 1;
            }
            // Dividend sign
            if (b_ib == 0 && b_zb == 1) {
                // b = 0, so b is assumed to always have positive sign
                b_s = 0;
            }

            // if (a_zb == 1 && b_zb == 1) {
            //     // A division of the form 0/0 is NaN
            //     div_nb = 1;
            // } else if (b_zb == 1) {
            //     // A division of the form x/0 for non-zero x is Inf
            //     div_ib = 1;
            // } else if (a_ib == 1 && b_ib == 1) {
            //     // An Inf/Inf division is NaN
            //     div_nb = 1;
            // } else if (a_ib == 1) {
            //     // A division of the form Inf/x for finite non-zero x is Inf
            //     div_ib = 1;
            // } else if (a_zb == 1 || b_ib == 1) {
            //     // Divisions of the form 0/x for non-zero x or y/Inf for finite y are zero.
            //     div_zb = 1;
            // }
        }
        this->mul_flags_table[i] = (mul_ib << 2) | (mul_nb << 1) | mul_zb;
        this->div_flags_table[i] = (b_s << 3) | (div_ib << 2) | (div_nb << 1) | div_zb;
    }
}

void NSCtables::set_exp_flags_tables() {
    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to the exponent of operation a @ b, where @ denotes
    // an arithmetic operation (+,-,* or /). The meaning of each bit is the following:
    // 1. Inf flag of the computed a @ b
    // 2. Zero flag of the computed a @ b
    // 3. Flag indicating if the exponent of the computed a @ b is equal to 0 (mod 128)
    // 4. Flag indicating if the exponent of the computed a @ b is equal to 127 (mod 128)
    // 5. 8th bit of the exponent of the computed a @ b
    // 6. 9th bit of the exponent of the computed a @ b
    // The function f(x,y) returns two bits: the Inf and zero flags of a @ b, in that order.
    uint8_t ijmax = (1 << 7);
    this->op_exp_flags_table = std::vector<uint8_t>(ijmax);
    for (uint8_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t ret_ib = input & 1;
        input >>= 1;
        uint8_t ret_zb = input & 1;
        input >>= 1;
        uint8_t ret_exp_eq_0_mod128 = input & 1;
        input >>= 1;
        uint8_t ret_exp_eq_127_mod128 = input & 1;
        input >>= 1;
        uint8_t ret_exp_b8 = input & 1;
        input >>= 1;
        uint8_t ret_exp_b9 = input & 1;
        if (ret_ib != 0 || ret_zb != 0) {
            // The exponent doesn't matter in this case
        } else if (ret_exp_b9 == 1) {
            // The 9th bit of the exponent must be identically zero, unless there's an
            // under/overflow. If all flags are off then the exponents of a and b are between 1
            // and 254. In the case of overflow, the maximum value the exponent can take for
            // addition/subtraction is 254+1 (no overflow in this case). For multiplication, the
            // maximum possible value is 254+254+1-127 = 512 - 128 - 2 = 0b101111110. For
            // division, the maximum possible value is 254-1+127 = 512 - 128 - 4 = 0b101111100.
            // The minimum value the exponent can take for addition/subtraction is 1-26 =
            // 512 - 25 (mod 512) = 0b111100111. For multiplication, the minimum possible value
            // is 1+1-127 = 512 - 128 + 3 (mod 512) = 0b110000011. For division, the minimum
            // possible value is 1-254-1+127 = 512 - 128 + 1 (mod 512) = 0b110000001. In general
            // we conclude that there is overflow iff the last two bits of the exponent are
            // 0b10, and there is underflow iff the last two bits of the exponent are 0b11.
            // Overflow is interpreted as an Inf (the correct sign is assumed to have been
            // computed previously). Underflow is interpreted as zero and the sign doesn't
            // matter. This is only true if the flags as computed to this point are off.
            ret_ib = (ret_exp_b8 == 0);
            ret_zb = (ret_exp_b8 == 1);
        } else if (ret_exp_b8 == 0 && ret_exp_eq_0_mod128 == 1) {
            // The exponent did not underflow, but it is equal to the minimum value of 0.
            // In this case the result is interpreted as zero, and the sign doesn't matter.
            ret_zb = 1;
        } else if (ret_exp_b8 == 1 && ret_exp_eq_127_mod128 == 1) {
            // The exponent did not overflow, but it is equal to the maximum value of 255.
            // In this case the result is interpreted as an Inf (the correct sign is assumed
            // to have been computed previously).
            ret_ib = 1;
        }
        this->op_exp_flags_table[i] = (ret_zb << 1) | ret_ib;
    }
}

void NSCtables::set_log_tables() {
    // input-output table of the 'log_b10' function f(x,y), where x and y are 8-bit additive
    // shares of the uint z < 2^8.
    // The function returns a 10-bit uint b10 < 2^10 such that
    // 2^19 <= (b10 + 1) * (2^9 + z) < 2^19 * (1 + 2^-9), or equivalently
    // 2^19/(2^9 + z) - 1 <= b10 < 2^19/(2^9 + z) - 1 + 2^10/(2^9 + z).
    // It can be shown that we can choose b10 = ceil(2^19/(2^9 + z)) - 1. Notice that
    // b10(z=2^8-1) = 683 and b10(z=0) = 1023 = 2^10-1, so there is no under/overflow.
    // We also compute r10 = -log(2^-10 * (b10 + 1)). If b10 < 1023 then r10 >= 2^-10. Note
    // that 0 <= r10 < 0.5, so if we use 36 fractional bits we obtain at least 26 bits of
    // relative precision. To summarize, we also return t10 = floor(2^36 * r10), concatenated to
    // the left of b10. As that r10 < 0.5 the 36th bit of t10 is always 0. Also, notice that
    // b10 >= ceil(2^19/(2^9 + 2^8)) - 1 = 682 >= 2^9, so the 10th bit of b10 is always 1.
    uint16_t ijmax = (1 << 8);
    uint64_t b10_mask = (uint64_t(1) << 10) - 1;
    uint64_t t10_mask = (uint64_t(1) << 36) - 1;
    this->log_b10_table = std::vector<uint64_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint64_t input = i;
        uint64_t num = (1 << 19);
        uint64_t den = (1 << 9) + input;
        uint64_t b10 = num / den - 1;
        b10 += ((num % den) == 0) ? 0 : 1;
        uint64_t t10 = (uint64_t)std::floor(std::ldexp(
            -std::log(std::ldexp(double(b10 + 1), -10)), 36));
        log_b10_table[i] = ((t10 & t10_mask) << 10) | (b10 & b10_mask);
    }

    // input-output table of the 'log_b11' function f(x,y), where x and y are 7-bit additive
    // shares of the uint z < 2^8.
    // The function returns a 9-bit uint b11 < 2^9 such that
    // 2^19 * (1 - 2^-9) <= (2^9 + b11) * (2^9 + 2^8 + z + 1 - 2^-14) < 2^19, or equivalently
    // 2^19/(2^9 + 2^8 + z + 1 - 2^-14) - 2^9 - 2^10/(2^9 + 2^8 + z + 1 - 2^-14) <= b11 <
    // 2^19/(2^9 + 2^8 + z + 1 - 2^-14) - 2^9.
    // It can be shown that we can choose b11 = ceil(2^19/(2^9 + 2^8 + z + 1 - 2^-14)) - 2^9 - 1.
    // Notice that b11(z=2^8-1) = 0 and b11(z=0) = 169, so there is no under/overflow.
    // We also compute r11 = log(2^-9 * (2^9 + b11)). If b11 > 0 then r11 >= 2^-10. Note
    // that 0 <= r11 < 0.5, so if we use 36 fractional bits we obtain at least 26 bits of
    // relative precision. To summarize, we also return t11 = floor(2^36 * r11), concatenated to
    // the left of b11. As that r11 < 0.5 the 36th bit of t11 is always 0. Also, notice that
    // b11 <= ceil(2^19/(2^9 + 2^8)) - 2^9 - 1 < 2^8, so the 9th bit of b11 is always 0.
    // Finally, we return the carry (x+y)>>8, concatenated as a single bit to the right of b11.
    ijmax = (1 << (8+1));
    uint64_t input_mask = (uint64_t(1) << 8) - 1;
    uint64_t b11_mask = (uint64_t(1) << 9) - 1;
    uint64_t t11_mask = (uint64_t(1) << 36) - 1;
    this->log_b11_table = std::vector<uint64_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint64_t input = i & input_mask;
        uint64_t carry = (i >> 8);
        uint64_t num = (1 << 19);
        uint64_t den = (1 << 9) + (1 << 8) + input + 1;
        num *= (uint64_t(1) << 14);
        den = den * (uint64_t(1) << 14) - 1;
        uint64_t b11 = num / den - (1 << 9) - 1;
        b11 += ((num % den) == 0) ? 0 : 1;
        uint64_t t11 = (uint64_t)std::floor(std::ldexp(
            std::log(std::ldexp(double((1 << 9) + b11), -9)), 36));
        log_b11_table[i] = ((t11 & t11_mask) << 10) | ((b11 & b11_mask) << 1) | (carry & 1);
    }

    // input-output table of the 'log_f0' function f(x,y), where x and y are 1-bit xor shares.
    // of z.
    // The function returns 2^26 - 1 if z = 0, and 2^26 otherwise.
    this->log_f0_table = std::vector<uint64_t>(2);
    log_f0_table[1] = (uint64_t(1) << 26);
    log_f0_table[0] = log_f0_table[1] - 1;

    // input-output table of the 'log_sign' function f(x,y), where x and y are 3-bit XOR shares
    // containing flag information related to the log(z), where z is a float. The meaning of
    // each bit is the following:
    // 1. Sign bit of z's modified exponent (the modified exponent is either the original
    //    exponent or the original exponent plus 1, depending on whether z's mantissa is <= 3/2
    //    or not)
    // 2. Flag indicating if z's modified exponent is equal to 0
    // 3. Sign bit of the logarithm of z's modified mantissa (the modified mantissa is either
    //    the original mantissa or half the original mantissa depending on whether z's
    //    mantissa is <= 3/2)
    // The function f(x,y) returns one bits: the sign bit of log(z)
    ijmax = (1 << 3);
    this->log_sign_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t exp_sign = input & 1;
        input >>= 1;
        uint8_t exp_zb = input & 1;
        input >>= 1;
        uint8_t log_m_sign = input & 1;
        // Let e and m be z's modified exponent and mantissa, respectively.
        if (exp_zb == 1) {
            // e = 0, so log(z) = log(m) and the sign of log(z) is the same as the sign of
            // log(m).
            this->log_sign_table[i] = log_m_sign;
        } else {
            // e != 0, so log(z) = e*log(2) + log(m). m satisfies 3/4 <= m < 3/2, so
            // |log(m)| < log(2)*(1-2^-23) <= |e*log(2)|. Thus, the sign of log(z) is the sign
            // of e.
            this->log_sign_table[i] = exp_sign;
        }
    }

    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to the exponent of operation log(a), where a is a
    // floating point number. The meaning of each bit is the following:
    // 1. Sign bit of a
    // 2. NaN flag a
    // 3. Inf flag of a
    // 4. Zero flag of a
    // 5. Sign bit of log(a); where log(a) is computed using a's exponent and mantissa, and
    //    ignoring a's flags and sign bit.
    // The function f(x,y) returns three bits: the sign bit of log(a), and the NaN and Inf flags
    //  of log(a), in that order.
    ijmax = (1 << 5);
    this->log_flags_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_s = input & 1;
        input >>= 1;
        uint8_t a_nb = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t a_zb = input & 1;
        input >>= 1;
        uint8_t ret_s = input & 1;
        input >>= 1;
        uint8_t ret_nb = 0, ret_ib = 0;
        if (a_nb == 1) {
            // a = NaN, so log(a) = NaN
            ret_nb = 1;
        } else if (a_ib == 1 && a_s == 1) {
            // a = -Inf, so log(a) = NaN
            ret_nb = 1;
        } else if (a_ib == 1 && a_s == 0) {
            // a = +Inf, so log(a) = +Inf
            ret_s = 0; ret_ib = 1;
        } else if (a_zb == 1) {
            // a = 0, so log(a) = -Inf
            ret_s = 1; ret_ib = 1;
        } else if (a_s == 1) {
            // a is finite and a < 0, so log(a) = NaN
            ret_nb = 1;
        } else {
            // a is finite and a > 0, so log(a) is a finite number. The sign of log(a) and its
            // zero flag are determined by the exponent and mantissa of a. In this case the
            // sign flag is given by the 5th bit of the table's input.
            ret_nb = 0; ret_ib = 0;
        }
        this->log_flags_table[i] = (ret_ib << 2)| (ret_nb << 1) | ret_s;
    }
}

void NSCtables::set_comp_tables() {
    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to operation a < b, where a and b are floats.
    // The meaning of each bit is the following:
    // 1. Sign bit of a
    // 2. Inf flag of a
    // 3. Zero flag of a
    // 4. Sign bit of b
    // 5. Inf flag of b
    // 6. Zero flag of b
    // The function f(x,y) returns two bits:
    // 1. a < b, as determined from flags of a and b, assuming that neither a nor b are NaN
    //    and the 2nd output bit is 0. If the 2nd output bit is 1 then this bit is the sign
    //    bit of a.
    // 2. Flag indicating that a < b, assuming that neither a nor b are NaN, cannot be
    //    determined from their flags alone. If this bit is 0 then a < b is given by the 1st
    //    output bit. Otherwise, the 1st output bit provides the sign of a.
    uint16_t ijmax = (1 << 6);
    this->lt_process_flags_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_s = input & 1;
        input >>= 1;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t a_zb = input & 1;
        input >>= 1;
        uint8_t b_s = input & 1;
        input >>= 1;
        uint8_t b_ib = input & 1;
        input >>= 1;
        uint8_t b_zb = input & 1;
        uint8_t ret_lt = 0, ret_ud = 0;
        if (a_ib == 1 || b_ib == 1) {
            // |a| = inf or |b| = inf
            if (a_ib == 1 && b_ib == 1) {
                // |a| = inf and |b| = inf
                if (a_s == 1 && b_s == 0) {
                    // a = -inf and b = +inf, so a < b is true.
                    ret_lt = 1;
                }
                // In any other case, a < b is false.
            } else {
                // exactly one of |a| and |b| is inf.
                if ((a_ib == 1 && a_s == 1) || (b_ib == 1 && b_s == 0)) {
                    // a = -inf or b = +inf. In either case a < b is true.
                    ret_lt = 1;
                }
                // In any other case, a < b is false.
            }
        } else if (a_zb == 1 || b_zb == 1) {
            // Both a and b are finite. Moreover, a = 0 or b = 0.
            if (!(a_zb == 1 && b_zb == 1)) {
                // Exactly ane of a and b is zero.
                if ((a_zb == 1 && b_s == 0) || (b_zb == 1 && a_s == 1)) {
                    // a = 0 and b > 0, or b = 0 and a < 0. In either case a < b is true.
                    ret_lt = 1;
                }
                // In any other case, a < b is false.
            }
            // Otherwise, a = b = 0, and so a < b is false.
        } else if (a_s != b_s) {
            // Both a and b are finite and non-zero, and they have opposite signs
            if (a_s == 1) {
                // a < 0, so b > 0 and a < b is true.
                ret_lt = 1;
            }
            // Otherwise we have that a > 0, so b < 0 and a < b is false.
        } else {
            // Both a and b are finite and non-zero, and they have the same sign. The truth
            // value of a < b cannot be determined with only this information. In this case
            // we set 'ret_ud = 1' and we set ret_lt to be equal to the sign bit of a.
            ret_ud = 1;
            ret_lt = a_s;
        }
        this->lt_process_flags_table[i] = (ret_ud << 1) | ret_lt;
    }

    // input-output table of the function f(x,y), where x and y are 6-bit XOR shares
    // containing flag information related to operation a < b, where a and b are floats.
    // The meaning of each bit is the following:
    // 1. b.m - a.m < 0
    // 2. a.m - b.m < 0
    // 3. a.e - b.e == 0
    // 4. a.e - b.e < 0
    // 5. a < b, as determined from flags of a and b, assuming that neither a nor b are NaN
    //    and the 6th input bit is 0. If the 6th input bit is 1 then this bit is the sign bit
    //    of a.
    // 6. Flag indicating that a < b, assuming that neither a nor b are NaN, cannot be
    //    determined from their flags alone. If this bit is 0 then a < b is given by the 5th
    //    input bit. Otherwise, the 5th input bit provides the sign of a.
    // The function f(x,y) returns a single bit: a < b, assuming that neither a nor b are NaN.
    ijmax = (1 << 6);
    this->lt_nonan_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t neg_m_diff_sign = input & 1;
        input >>= 1;
        uint8_t m_diff_sign = input & 1;
        input >>= 1;
        uint8_t exp_diff_is_zero = input & 1;
        input >>= 1;
        uint8_t exp_diff_sign = input & 1;
        input >>= 1;
        uint8_t a_s = input & 1;
        input >>= 1;
        uint8_t a_lt_b_ud = input & 1;
        uint8_t a_lt_b = 0;
        if (a_lt_b_ud == 0) {
            // The value of a < b is determined by their flags alone. In this case the value
            // of a < b is stored in a_s
            a_lt_b = a_s;
        } else {
            // The value of a < b cannot be determined by their flags alone. This means that
            // both a and b are finite and non-zero, and they have the same sign. In this case
            // the sign of a is stored in a_s.
            if (a_s == 0 && (exp_diff_sign == 1 ||
            (exp_diff_is_zero == 1 && m_diff_sign == 1))) {
                // a > 0 and |a| < |b|, so a < b is true.
                a_lt_b = 1;
            } else if (a_s == 1 && ((exp_diff_sign == 0 && exp_diff_is_zero == 0) ||
            (exp_diff_is_zero == 1 && neg_m_diff_sign == 1))) {
                // a < 0 and |b| < |a|, so a < b is true.
                a_lt_b = 1;
            }
            // In any other case a < b is false.
        }
        this->lt_nonan_table[i] = a_lt_b;
    }

    // input-output table of the function f(x,y), where x and y are 5-bit XOR shares
    // containing flag information related to operation a == b, where a and b are floats.
    // The meaning of each bit is the following:
    // 1. Inf flag of a
    // 2. Zero flag of a
    // 3. Inf flag of b
    // 4. Zero flag of b
    // 5. XOR of the sign bits of a and b
    // The function f(x,y) returns two bits:
    // 1. a == b, as determined from flags of a and b, assuming that neither a nor b are NaN
    //    and the 2nd output bit is 0. If the 2nd output bit is 1 then this bit is zero.
    // 2. Flag indicating that a == b, assuming that neither a nor b are NaN, cannot be
    //    determined from their flags alone. If this bit is 0 then a == b is given by the 1st
    //    output bit. Otherwise, the 1st output bit is zero.
    ijmax = (1 << 5);
    this->eq_process_flags_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t a_ib = input & 1;
        input >>= 1;
        uint8_t a_zb = input & 1;
        input >>= 1;
        uint8_t b_ib = input & 1;
        input >>= 1;
        uint8_t b_zb = input & 1;
        uint8_t a_s_neq_b_s = input & 1;
        uint8_t ret_eq = 0, ret_ud = 0;
        if (a_ib == 1 || b_ib == 1) {
            // |a| = inf or |b| = inf
            if (a_ib == b_ib && a_s_neq_b_s == 0) {
                // |a| = |b| = inf and both a and b have the same sign, so a == b is true.
                ret_eq = 1;
            }
            // In any other case, a == b is false.
        } else if (a_zb == 1 || b_zb == 1) {
            // Both a and b are finite. Moreover, a = 0 or b = 0.
            if (a_zb == b_zb) {
                // a = b = 0, so a == b is true.
                ret_eq = 1;
            }
            // In any other case, a == b is false.
        } else if (a_s_neq_b_s == 0) {
            // Both a and b are finite and non-zero, and they have the same sign. The truth
            // value of a == b cannot be determined with only this information. In this case
            // we set 'ret_ud = 1'. The value of 'ret_eq' in this case doesn't matter, so we
            // simply set it to zero.
            ret_ud = 1;
        }
        // If none of the previous conditions hold then both a and b are finite and non-zero,
        // and they have opposite signs. In this case a == b is false.
        this->eq_process_flags_table[i] = (ret_ud << 1) | ret_eq;
    }

    // input-output table of the function f(x,y), where x and y are 5-bit XOR shares
    // containing flag information related to operation a == b, where a and b are floats.
    // The meaning of each bit is the following:
    // 1. b.m - a.m < 0
    // 2. a.m - b.m < 0
    // 3. a.e - b.e == 0
    // 4. a == b, as determined from flags of a and b, assuming that neither a nor b are NaN
    //    and the 5th input bit is 0. If the 5th input bit is 1 then this bit is ignored.
    // 5. Flag indicating that a == b, assuming that neither a nor b are NaN, cannot be
    //    determined from their flags alone. If this bit is 0 then a == b is given by the 4th
    //    input bit. Otherwise, the 4th input bit is ignored.
    // The function f(x,y) returns a single bit: a < b, assuming that neither a nor b are NaN.
    ijmax = (1 << 5);
    this->eq_nonan_table = std::vector<uint8_t>(ijmax);
    for (uint16_t i = 0; i < ijmax; i++) {
        uint8_t input = i;
        uint8_t neg_m_diff_sign = input & 1;
        input >>= 1;
        uint8_t m_diff_sign = input & 1;
        input >>= 1;
        uint8_t exp_diff_is_zero = input & 1;
        input >>= 1;
        uint8_t a_eq_b_from_flags = input & 1;
        input >>= 1;
        uint8_t a_eq_b_ud = input & 1;
        uint8_t a_eq_b = 0;
        if (a_eq_b_ud == 0) {
            // The value of a == b is determined by their flags alone. In this case the value
            // of a == b is stored in a_eq_b_from_flags
            a_eq_b = a_eq_b_from_flags;
        } else {
            // The value of a == b cannot be determined by their flags alone. This means that
            // both a and b are finite and non-zero, and they have the same sign.
            if (exp_diff_is_zero == 1 && m_diff_sign == 0 && neg_m_diff_sign == 0) {
                // a.e = b.e and a.m = b.m, so a == b is true.
                a_eq_b = 1;
            }
            // In any other case a == b is false.
        }
        this->eq_nonan_table[i] = a_eq_b;
    }
}
