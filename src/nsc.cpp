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

#include "nsc.h"
#include <cstdint>
#include <utility>

namespace nsc {

BoolArray NOT(NSCtool *tool, BoolArray &&x) { // Negate in-place
    if (tool->party == nsc::ALICE) {
        int sz = x.size;
        for (int i = 0; i < sz; i++) x.data[i] = (x.data[i] & 1) ? 0 : 1;
    } else {
        x.is_locally_public = false;
    }
    return x;
}
BoolArray NOT(NSCtool *tool, const BoolArray &x) {
    BoolArray ret = x;
    return NOT(tool, std::move(ret));
}


BoolArray XOR(NSCtool *tool, const BoolArray &x, const BoolArray &y) {
    assert(x.size == y.size);
    int sz = x.size;
    BoolArray ret = x;
    for (int i = 0; i < sz; i++) ret.data[i] ^= y.data[i];
    ret.is_locally_public ^= y.is_locally_public;
    return ret;
}


BoolArray BOOLOP(NSCtool *tool, const BoolArray &x, const BoolArray &y,
    bool do_and = true) {
    assert(x.size == y.size);
    assert(x.is_secret_share && y.is_secret_share);
    int sz = x.size;
    std::vector<uint8_t> data_vec(sz);
    for (int i = 0; i < sz; i++) data_vec[i] = ((y.data[i] & 1) << 1) | (x.data[i] & 1);
    tool->setup_rOT_threads(sz, 2);
    data_vec = LUT_private_fun(tool, 0, 0,
        do_and ? tool->tables.and_table : tool->tables.or_table, data_vec.data(),
        sz, 2, 1, 1, true, false);
    BoolArray ret(sz);
    memcpy(ret.data, data_vec.data(), sz * sizeof(uint8_t));
    return ret;
}
BoolArray AND(NSCtool *tool, const BoolArray &x, const BoolArray &y) {
    return BOOLOP(tool, x, y, true);
}
BoolArray OR(NSCtool *tool, const BoolArray &x, const BoolArray &y) {
    return BOOLOP(tool, x, y, false);
}


BoolArray if_else(NSCtool *tool, const BoolArray &cond, const BoolArray &x,
    const BoolArray &y) {
    assert(cond.size == x.size && cond.size == y.size);
    assert(cond.is_secret_share && x.is_secret_share && y.is_secret_share);
    int sz = cond.size;
    vector<uint8_t> x_vec = {x.data, x.data + sz};
    vector<uint8_t> y_vec = {y.data, y.data + sz};
    std::vector<std::vector<uint8_t> const *> choices = {&y_vec, &x_vec};
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    std::vector<uint8_t> data_vec = bit_filter(tool, 0, choices, cond.data,
        sz, 1, 1, true, 1);
    BoolArray ret(sz);
    memcpy(ret.data, data_vec.data(), sz * sizeof(uint8_t));
    return ret;
}


F32Array if_else(NSCtool *tool, const BoolArray &cond, const F32Array &x,
    const F32Array &y) {
    assert(cond.size == x.size && cond.size == y.size);
    assert(cond.is_secret_share && x.is_secret_share && y.is_secret_share);
    int sz = cond.size;
    std::vector<F32Array const *> choices = {&y, &x};
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    return filter(tool, 0, choices, cond.data, sz, 1);
}


template <typename TX, typename TY>
std::vector<std::vector<uint64_t>> fast_carry_ext(NSCtool *tool, int tt, int tid, int sz,
    const TX *x, int x_bits, int x_ext_bits, bool xlb_is_1 = true, const TY *y = nullptr,
    int y_bits = 0, int y_ext_bits = 0, bool ylb_is_1 = true) {
    // WARN: This function uses 'fp_op_dir[tid]' and may use 'fp_op_rev[tid]'.
    // Extend carry bits of the mantissa's shares for x and y in parallel. x and y must be of
    // the same type and size. The last bit of x and y, either 0 or 1, must be publicly known.
    // If the last bit of x is 1, then 'xlb_is_1' must be true, and similarly for y and
    // 'ylb_is_1'.

    // First we need the last bit of the mantissa shares. These bits are used to compute and
    // extend the carry bit
    bool do_y = (y != nullptr);
    assert(0 <= tt && tt < 3);
    assert(do_y ^ (tt != 2));
    std::vector<uint64_t> x_m_ext, y_m_ext;
    std::vector<uint8_t> x_m_lastbit, y_m_lastbit;

    assert(x_bits <= 8*sizeof(TX) && x_ext_bits > 0);
    assert(x_bits + x_ext_bits <= 8*sizeof(uint64_t));
    x_m_lastbit = std::vector<uint8_t>(sz);
    for (int i = 0; i < sz; i++) x_m_lastbit[i] = (x[i] >> (x_bits - 1));
    std::function<void(int,int)> x_task = [tool, sz, &x_m_lastbit, &x_m_ext, xlb_is_1,
    x_ext_bits](int tt, int tid){
        x_m_ext = LUT_private_fun(tool, tt, tid, tool->tables.carry_ext_tables[xlb_is_1],
            x_m_lastbit.data(), sz, 1, x_ext_bits, 0, false, true);};

    // WARN: DO NOT declare vars inside the if-block if a thread is gonna use them. These vars
    // will be destroyed after exiting the if-block, causing undefined behavior. Any vars used
    // by a thread must be on the same scope as the corresponding wait call. This will ensure
    // that the vars are not destroyed before the thread finishes its task.
    std::function<void(int,int)> y_task; // TODO: this var may not be needed
    if (do_y) {
        tool->set_task(0, tid, std::move(x_task));
        assert(y_bits <= 8*sizeof(TY) && y_ext_bits > 0);
        assert(y_bits + y_ext_bits <= 8*sizeof(uint64_t));
        y_m_lastbit = std::vector<uint8_t>(sz);
        for (int i = 0; i < sz; i++) y_m_lastbit[i] = (y[i] >> (y_bits - 1));
        tool->set_task(1, tid, [tool, sz, &y_m_lastbit, &y_m_ext, ylb_is_1, y_ext_bits
        ](int tt, int tid){
            y_m_ext = LUT_private_fun(tool, tt, tid, tool->tables.carry_ext_tables[ylb_is_1],
                y_m_lastbit.data(), sz, 1, y_ext_bits, 0, false, true);});

        // "Zhu Li, do the thing"
        tool->th_scheduled[0][tid].notify_all(); tool->th_scheduled[1][tid].notify_all();
        tool->wait_task(0, tid); tool->wait_task(1, tid);
    } else {
        x_task(tt, tid);
    }

    // Concatenate the extension shares
    uint64_t x_mask = (x_bits==8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1)<<x_bits) - 1);
    for (int i = 0; i < sz; i++) x_m_ext[i] = (x_m_ext[i] << x_bits) | (x[i] & x_mask);
    if (do_y) {
        uint64_t y_mask = (y_bits==8*sizeof(uint64_t)) ? -uint64_t(1) :
            ((uint64_t(1)<<y_bits) - 1);
        for (int i = 0; i < sz; i++) y_m_ext[i] = (y_m_ext[i] << y_bits) | (y[i] & y_mask);
    }

    if (do_y) return {x_m_ext, y_m_ext};
    return {x_m_ext};
}


template <typename TI>
std::pair<std::vector<uint8_t>, uint8_t> truncate_bits_blocks(NSCtool *tool, TI *x, int sz,
    uint8_t n_bits, const std::vector<uint8_t> &block_bits) {
    // WARN: This function may use 'fp_op_dir[0]', 'fp_op_rev[0]', 'fp_op_dir[1]' and
    // 'fp_op_rev[1]', in that order.
    assert(8*sizeof(TI) <= 64 && n_bits <= 8*sizeof(TI));
    assert(sz > 0);
    uint8_t n_blocks = block_bits.size();
    assert(0 < n_blocks && n_blocks <= 4);
    assert(1 < n_blocks); // TODO: Remove after implementing the efficient case of one block.
    uint8_t t_bits = 0;
    for (uint8_t k = 0; k < n_blocks; k++) {
        assert(0 < block_bits[k] && block_bits[k] <= 8);
        t_bits += block_bits[k];
    }
    assert(0 < t_bits && t_bits < n_bits);
    uint64_t comm_bits = 0; // TODO: delete

    // Truncate the first 't_bits' bits ox 'x' and write the result to 'y' in-place. To do this
    // we need to correct the additive shares by adding the appropriate carry bit.
    // First we divide these 't_bits' bits into at 'n_blocks' blocks, wtih block 'i' having
    // size 'block_bits[i]'. Then we compute the possible output carries for each input carry
    // (using XOR-shares).
    std::vector<std::vector<uint8_t>> x_blocks(n_blocks);
    std::vector<std::vector<uint8_t>> carry_bits_blocks(n_blocks);
    std::vector<uint64_t> block_masks(n_blocks);
    std::vector<int> rOT_bits(4, 0);
    for (uint8_t k = 0; k < n_blocks; k++) {
        x_blocks[k] = std::vector<uint8_t>(sz);
        carry_bits_blocks[k] = std::vector<uint8_t>(sz);
        block_masks[k] = (uint64_t(1) << block_bits[k]) - 1;
        rOT_bits[k] = block_bits[k];
    }
    for (int i = 0; i < sz; i++) {
        uint64_t m_ext_i = uint64_t(x[i]);
        for (uint8_t k = 0; k < n_blocks; k++) {
            x_blocks[k][i] = m_ext_i & block_masks[k];
            m_ext_i >>= block_bits[k];
        }
    }
    tool->setup_rOT_threads(sz, rOT_bits[0], rOT_bits[2], 0, rOT_bits[1], rOT_bits[3]);
    tool->set_task(0, 0, [tool, sz, &block_bits, &x_blocks, &carry_bits_blocks
    ](int tt, int tid){
        // For the first block we know there's no input carry
        carry_bits_blocks[0] = LUT_private_fun(tool, tt, tid,
            tool->tables.possible_carries_tables[block_bits[0]-1], x_blocks[0].data(),
            sz, block_bits[0], 1, 1, false, true);});
    comm_bits += ((uint64_t(1) << block_bits[0])*1 + block_bits[0])*sz/2; // TODO: delete
    if (n_blocks >= 2) {
        tool->set_task(1, 0, [tool, sz, &block_bits, &x_blocks, &carry_bits_blocks
        ](int tt, int tid){
            carry_bits_blocks[1] = LUT_private_fun(tool, tt, tid,
                tool->tables.possible_carries_tables[block_bits[1]-1], x_blocks[1].data(),
                sz, block_bits[1], 2, 2, false, true);});
        comm_bits += ((uint64_t(1) << block_bits[1])*2 + block_bits[1])*sz/2; // TODO: delete
    }
    if (n_blocks >= 3) {
        tool->set_task(0, 1, [tool, sz, &block_bits, &x_blocks, &carry_bits_blocks
        ](int tt, int tid){
            carry_bits_blocks[2] = LUT_private_fun(tool, tt, tid,
                tool->tables.possible_carries_tables[block_bits[2]-1], x_blocks[2].data(),
                sz, block_bits[2], 2, 2, false, true);});
        comm_bits += ((uint64_t(1) << block_bits[2])*2 + block_bits[2])*sz/2; // TODO: delete
    }
    if (n_blocks >= 4) {
        tool->set_task(1, 1, [tool, sz, &block_bits, &x_blocks, &carry_bits_blocks
        ](int tt, int tid){
            carry_bits_blocks[3] = LUT_private_fun(tool, tt, tid,
                tool->tables.possible_carries_tables[block_bits[3]-1], x_blocks[3].data(),
                sz, block_bits[3], 2, 2, false, true);});
        comm_bits += ((uint64_t(1) << block_bits[3])*2 + block_bits[3])*sz/2; // TODO: delete
    }
    tool->run_tasks();
    // TODO: Reduce the number of rounds for the case of only one block
    // Next we take each possible carry bit from each block to compute the final carry bit
    uint8_t bit2_mask = (1 << 2) - 1;
    std::vector<uint8_t> carry_bits_merged(sz);
    for (int i = 0; i < sz; i++) {
        carry_bits_merged[i] = carry_bits_blocks[0][i] & 1;
        int bit_pos = 1;
        for (uint8_t k = 1; k < n_blocks; k++) {
            carry_bits_merged[i] |= (carry_bits_blocks[k][i] & bit2_mask) << bit_pos;
            bit_pos += 2;
        }
    }

    // Return the possible carry bits of each block
    tool->trunc_bits += comm_bits; // TODO: delete
    return std::make_pair(std::move(carry_bits_merged), t_bits);
}


template <typename TI, typename TO>
std::vector<uint64_t> truncate_bits_final(NSCtool *tool, int tt, int tid, TI *x, int sz,
    uint8_t n_bits, uint8_t n_blocks, uint8_t t_bits, std::vector<uint8_t> &carry_bits_merged,
    TO *y, bool cheap_carry = false) {
    // TODO: Reduce the number of rounds for the case of only one block
    // We compute the final carry even if there's only one block, as this way we also extend the
    // size of the shares to match the correct length. If 'cheap_carry == true' then we only
    // compute 2-bit shares of the final carry. These shares are then extended to the correct
    // length using cheap zero-extension, at the cost of one more round but less comm. bits.
    uint64_t comm_bits = 0; // TODO: delete
    uint8_t carry_bw = cheap_carry ? 2 : n_bits-t_bits;
    std::vector<uint64_t> carry_bits_final = LUT_private_fun(tool, tt, tid,
        tool->tables.final_carry_bit_tables[n_blocks-1], carry_bits_merged.data(),
        sz, 2*n_blocks-1, carry_bw, 0, true, false);
    comm_bits += ((uint64_t(1)<<(2*n_blocks-1))*carry_bw + (2*n_blocks-1))*sz/2;//TODO: delete
    if (cheap_carry) {
        carry_bits_final = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz,
            carry_bits_final.data(), 2, n_bits-t_bits-2, false)[0];
        comm_bits += (2*(n_bits-t_bits-2) + 1)*sz/2; // TODO: delete
    }

    // Finally, we truncate and correct the mantissa shares (in-place)
    uint64_t x_mask = (uint64_t(1) << (n_bits-t_bits)) - 1;
    for (int i = 0; i < sz; i++)
        y[i] = ((uint64_t(x[i]) >> t_bits) + carry_bits_final[i]) & x_mask;

    // Return the carry bits
    tool->trunc_bits += comm_bits; // TODO: delete
    return carry_bits_final;
}


template <typename TI, typename TO>
std::vector<uint64_t> truncate_bits_inplace(NSCtool *tool, TI *x, int sz, uint8_t n_bits,
    const std::vector<uint8_t> &block_bits, TO *y, bool cheap_carry = false) {
    CTRACK;
    // WARN: This function may use 'fp_op_dir[0]', 'fp_op_rev[0]', 'fp_op_dir[1]' and
    // 'fp_op_rev[1]', in that order.
    // If 'cheap_carry == true' then an extra round is performed in exchange for less
    // communication bits.
    assert(n_bits <= sizeof(TI)*8);
    assert(n_bits <= sizeof(uint64_t)*8);

    // Split the bits to be truncated into blocks and compute the possible carry bit of each
    // block
    uint8_t n_blocks = block_bits.size();
    auto blocks_data = truncate_bits_blocks(tool, x, sz, n_bits, block_bits);
    uint8_t t_bits = blocks_data.second;
    assert(t_bits < n_bits && n_bits - t_bits <= 8*sizeof(TO));
    assert(cheap_carry == false || (n_bits - t_bits > 2));

    // Compute the final carry and truncate the shares of x
    tool->setup_rOT_threads((2*n_blocks-1 + cheap_carry)*sz, 1);
    std::vector<uint64_t> carry_bits_final = truncate_bits_final(tool, 0, 0, x, sz, n_bits,
        n_blocks, t_bits, blocks_data.first, y, cheap_carry);
    reveal(tool, nsc::ALICE, y, n_bits-t_bits, 0);

    // Return the carry bits
    return carry_bits_final;
}


template <typename TI, typename TO>
std::vector<uint64_t> truncate_bits_noblock(NSCtool *tool, int tt, int tid, TI *x, int sz,
    uint8_t n_bits, uint8_t t_bits, TO *y, bool cheap_carry = false) {
    CTRACK;
    // If 'cheap_carry == true' then an extra round is performed in exchange for less
    // communication bits.
    assert(n_bits <= sizeof(TI)*8);
    assert(n_bits <= sizeof(uint64_t)*8);
    assert(t_bits < n_bits && n_bits - t_bits <= 8*sizeof(TO));
    assert(t_bits <= 8);
    assert(cheap_carry == false || (n_bits - t_bits > 2));
    uint64_t comm_bits = 0; // TODO: delete

    uint8_t *choice_ptr = nullptr;
    std::vector<uint8_t> choice_vec;
    if constexpr(!std::is_same_v<TI, uint8_t>) {
        choice_vec = std::vector<uint8_t>(sz);
        TI t_mask = (t_bits == sizeof(TI)) ? -TI(1) : ((TI(1) << t_bits) - 1);
        for (int i = 0; i < sz; i++) choice_vec[i] = (x[i] & t_mask);
        choice_ptr = choice_vec.data();
    } else {
        choice_ptr = x;
    }

    uint8_t carry_bw = cheap_carry ? 2 : n_bits-t_bits;
    std::vector<uint64_t> carry_bits = LUT_private_fun(tool, tt, tid,
        tool->tables.carry_bit_tables[t_bits-1], choice_ptr, sz, t_bits, carry_bw, 0,
        false, true);
    comm_bits += ((uint64_t(1) << t_bits)*carry_bw + t_bits)*sz/2; // TODO: delete
    if (cheap_carry) {
        carry_bits = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz,
            carry_bits.data(), 2, n_bits-t_bits-2, false)[0];
        comm_bits += (2*(n_bits-t_bits-2) + 1)*sz/2; // TODO: delete
    }
    uint64_t x_mask = (uint64_t(1) << (n_bits-t_bits)) - 1;
    for (int i = 0; i < sz; i++)
        y[i] = ((uint64_t(x[i]) >> t_bits) + carry_bits[i]) & x_mask;

    tool->trunc_bits += comm_bits; // TODO: delete
    return carry_bits;
}


template <bool get_exp_diff, bool get_shifts>
std::vector<std::vector<uint8_t>> max_flags(NSCtool *tool, const F32Array &x,
    const F32Array &y) {
    assert(x.size == y.size);
    int sz = x.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint32_t m_mask = (1 << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent
    uint16_t bit8_mask = (1 << 8) - 1;

    // Compute difference of exponents. As the leftmost bit of each exponent is identically
    // zero, then the leftmost bit of the difference will tell us the sign of the difference.
    std::vector<uint16_t> exp_diff(sz);
    std::vector<uint8_t> exp_diff_8b(sz);
    for (int i = 0; i < sz; i++) {
        exp_diff[i] = (x.e[i] - y.e[i]) & e_mask;
        exp_diff_8b[i] = exp_diff[i] & bit8_mask;
    }

    // Truncate the first 24 bits of the mantissa difference. In parallel, we compute the carry
    // of the first 8 bits of the exponent difference. If requested; the exponent difference,
    // limited to 5 bits and for both signs, will be computed as XOR shares and returned. If the
    // shifts are not requested, we instead compute the choice bits for special cases of the
    // maximum.
    std::vector<uint32_t> m_diff;
    std::vector<uint8_t> p_shifts, n_shifts, zero_and_carry;
    uint8_t out_size = get_exp_diff ? 2 : 1;
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 8);
    tool->set_task(1, 1, [tool, sz, out_size, &exp_diff_8b, &zero_and_carry](int tt, int tid){
        zero_and_carry = LUT_private_fun(tool, tt, tid,
            tool->tables.zero_and_carry_tables[8-1], exp_diff_8b.data(),
            sz, 8, out_size, out_size, false, true);});
    if (get_shifts) {
        tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 8);
        tool->set_task(1, 2, [tool, sz, &exp_diff_8b, &p_shifts, &n_shifts](int tt, int tid){
            // The 6th bit of the output has the carry of the exponent difference.
            auto pn_shifts = LUT_private_fun(tool, tt, tid, tool->tables.limit_pn31_table,
                exp_diff_8b.data(), sz, 8, 10, 10, false, false);
            p_shifts = std::vector<uint8_t>(sz);
            n_shifts = std::vector<uint8_t>(sz);
            uint64_t bit5_mask = (1 << 5) - 1;
            for (int i = 0; i < sz; i++) {
                p_shifts[i] = pn_shifts[i] & bit5_mask;
                n_shifts[i] = (pn_shifts[i] >> 5) & bit5_mask;
            }
        });
        // Compute the differece of mantissas. As the leftmost bit of each mantissa is
        // identically one, then the leftmost bit of the difference will tell us the sign
        // of the difference.
        m_diff = std::vector<uint32_t>(sz);
        for (int i = 0; i < sz; i++) m_diff[i] = (x.m[i] - y.m[i]) & m_mask;
        std::vector<uint8_t> block_bits = {8, 8, 7};
        truncate_bits_inplace(tool, m_diff.data(), sz, m_bits, block_bits, m_diff.data());
    } else {
        // Compute the difference of mantissas and their negatives; we need to truncate both.
        m_diff = std::vector<uint32_t>(2*sz);
        for (int i = 0; i < sz; i++) m_diff[i] = (x.m[i] - y.m[i]) & m_mask;
        for (int i = 0; i < sz; i++) m_diff[sz+i] = (y.m[i] - x.m[i]) & m_mask;
        std::vector<uint8_t> block_bits = {8, 8, 7};
        truncate_bits_inplace(tool, m_diff.data(), 2*sz, m_bits, block_bits, m_diff.data());
    }

    // Finally, we compute the sign of the mantissa and exponent differences, and
    // concatenate them with the zero flag of the exponent difference.
    std::vector<uint8_t> flags(sz);
    std::vector<std::vector<uint8_t>> ret;
    for (int i = 0; i < sz; i++) {
        // Reusing variables to reduce allocations
        if (get_exp_diff) {
            // exp_diff_sign | exp_diff_is_zero | m_diff_sign
            flags[i] = ((((exp_diff[i] >> (e_bits - 1)) + (zero_and_carry[i] >> 1)) & 1) << 2) |
                ((zero_and_carry[i] & 1) << 1) | (m_diff[i] & 1);
        } else {
            // exp_diff_is_zero | m_diff_sign
            flags[i] = ((zero_and_carry[i] & 1) << 1) | (m_diff[i] & 1);
        }
    }
    if (!get_shifts) {
        // Shift all flags 1 bit to the left, and set the sign of the negative mantissa
        // difference to the 1st bit.
        for (int i = 0; i < sz; i++) flags[i] = (flags[i] << 1) | (m_diff[sz+i] & 1);
    }
    if (get_shifts) {
        ret = std::vector<std::vector<uint8_t>>(3);
        ret[0] = std::move(flags);
        ret[1] = std::move(p_shifts);
        ret[2] = std::move(n_shifts);
    } else {
        ret = std::vector<std::vector<uint8_t>>(1);
        ret[0] = std::move(flags);
    }
    reveal(tool, nsc::ALICE, x);
    reveal(tool, nsc::ALICE, y);
    reveal(tool, nsc::ALICE, m_diff.data(), 1, 0);
    if (get_shifts) {
        reveal(tool, nsc::ALICE, ret[1].data(), 5, 5); // p_shifts
        reveal(tool, nsc::ALICE, ret[2].data(), 5, 5); // n_shifts
    } else {
        reveal(tool, nsc::ALICE, m_diff.data()+sz, 1, 0);
    }

    return ret;
}


std::vector<std::vector<uint8_t>> lt_nonan(NSCtool *tool, const F32Array &x,
    const F32Array &y) {
    assert(x.size == y.size);
    int sz = x.size;

    // Compute if the less-than comparison is determined by special values, if present
    std::vector<uint8_t> xy_flags(sz);
    for (int i = 0; i < sz; i++) {
        xy_flags[i] = ((y.zb[i] & 1) << 5) | ((y.ib[i] & 1) << 4) | ((y.s[i] & 1) << 3) |
            ((x.zb[i] & 1) << 2) | ((x.ib[i] & 1) << 1) | (x.s[i] & 1);
    }
    reveal(tool, nsc::ALICE, xy_flags.data(), 6, 6);
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 6);
    tool->set_task(1, 2, [tool, sz, &xy_flags](int tt, int tid){
        // Reuse 'xy_flags'
        xy_flags = LUT_private_fun(tool, tt, tid, tool->tables.lt_process_flags_table,
            xy_flags.data(), sz, 6, 2, 2, true);});

    // In parallel compute flags for determining the maximum between x and y (ignoring the
    // zero/inf/nan flags and signs). This function runs the previously scheduled task.
    std::vector<uint8_t> max_flags_out = max_flags<true,false>(tool, x, y)[0];
    reveal(tool, nsc::ALICE, max_flags_out.data(), 4, 4);
    reveal(tool, nsc::ALICE, xy_flags.data(), 2, 2);

    // Concatenate all flags.
    uint8_t bit2_mask = (1 << 2) - 1, bit4_mask = (1 << 4) - 1;
    for (int i = 0; i < sz; i++)
        max_flags_out[i] = ((xy_flags[i] & bit2_mask) << 4) | (max_flags_out[i] & bit4_mask);

    // Compute less-than comparison via a LUT. In parallel we compure the OR of the inputs'
    // NaN flags.
    std::vector<uint8_t> nan_flags(sz);
    for (int i = 0; i < sz; i++) nan_flags[i] = ((y.nb[i] & 1) << 1) | (x.nb[i] & 1);
    tool->setup_rOT_threads(sz, 2, 0, 0, 6);
    tool->set_task(0, 0, [tool, sz, &nan_flags](int tt, int tid){
        // reuse 'nan_flags'
        nan_flags = LUT_private_fun(tool, tt, tid, tool->tables.or_table, nan_flags.data(),
            sz, 2, 1, 1, true);});
    tool->set_task(1, 0, [tool, sz, &max_flags_out, &xy_flags](int tt, int tid){
        // reuse 'xy_flags'
        xy_flags = LUT_private_fun(tool, tt, tid, tool->tables.lt_nonan_table,
            max_flags_out.data(), sz, 6, 1, 1, true);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, xy_flags.data(), 1, 1);

    return {xy_flags, nan_flags};
}


std::vector<std::vector<uint8_t>> eq_nonan(NSCtool *tool, const F32Array &x,
    const F32Array &y) {
    assert(x.size == y.size);
    int sz = x.size;

    // Compute if the less-than comparison is determined by special values, if present
    std::vector<uint8_t> xy_flags(sz);
    for (int i = 0; i < sz; i++) {
        xy_flags[i] = (((x.s[i] ^ y.s[i]) & 1) << 4) | ((y.zb[i] & 1) << 3) |
            ((y.ib[i] & 1) << 2) | ((x.zb[i] & 1) << 1) | (x.ib[i] & 1);
    }
    reveal(tool, nsc::ALICE, xy_flags.data(), 5, 5);
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 5);
    tool->set_task(1, 2, [tool, sz, &xy_flags](int tt, int tid){
        // Reuse 'xy_flags'
        xy_flags = LUT_private_fun(tool, tt, tid, tool->tables.eq_process_flags_table,
            xy_flags.data(), sz, 5, 2, 2, true);});

    // In parallel compute flags for determining the maximum between x and y (ignoring the
    // zero/inf/nan flags and signs). This function runs the previously scheduled task.
    std::vector<uint8_t> max_flags_out = max_flags<false,false>(tool, x, y)[0];
    reveal(tool, nsc::ALICE, max_flags_out.data(), 3, 3);
    reveal(tool, nsc::ALICE, xy_flags.data(), 2, 2);

    // Concatenate all flags.
    uint8_t bit2_mask = (1 << 2) - 1, bit3_mask = (1 << 3) - 1;
    for (int i = 0; i < sz; i++)
        max_flags_out[i] = ((xy_flags[i] & bit2_mask) << 3) | (max_flags_out[i] & bit3_mask);

    // Compute less-than comparison via a LUT. In parallel we compure the OR of the inputs'
    // NaN flags.
    std::vector<uint8_t> nan_flags(sz);
    for (int i = 0; i < sz; i++) nan_flags[i] = ((y.nb[i] & 1) << 1) | (x.nb[i] & 1);
    tool->setup_rOT_threads(sz, 2, 0, 0, 5);
    tool->set_task(0, 0, [tool, sz, &nan_flags](int tt, int tid){
        // reuse 'nan_flags'
        nan_flags = LUT_private_fun(tool, tt, tid, tool->tables.or_table, nan_flags.data(),
            sz, 2, 1, 1, true);});
    tool->set_task(1, 0, [tool, sz, &max_flags_out, &xy_flags](int tt, int tid){
        // reuse 'xy_flags'
        xy_flags = LUT_private_fun(tool, tt, tid, tool->tables.eq_nonan_table,
            max_flags_out.data(), sz, 5, 1, 1, true);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, xy_flags.data(), 1, 1);

    return {xy_flags, nan_flags};
}


BoolArray compare(NSCtool *tool, const F32Array &x, const F32Array &y,
    const uint8_t cmp_type) {
    // cmp_type = 0: less than
    // cmp_type = 1: greater than
    // cmp_type = 2: equal
    // cmp_type = 3: less or equal than
    // cmp_type = 4: greater or equal than
    // cmp_type = 5: not equal
    assert(cmp_type <= 5);
    assert(x.size == y.size);
    int sz = x.size;

    // Compute the comparison assuming none of the inputs are NaN
    std::vector<std::vector<uint8_t>> out;
    bool negate_out = false;
    if (cmp_type == 0) { // less-than
        out = lt_nonan(tool, x, y);
    } else if (cmp_type == 1) { // greater-than
        out = lt_nonan(tool, y, x);
    } else if (cmp_type == 2) { // equal
        out = eq_nonan(tool, y, x);
    } else {
        negate_out = true;
        if (cmp_type == 3) { // less-or-equal-than
            out = lt_nonan(tool, y, x);
        } else if (cmp_type == 4) { // greater-or-equal-than
            out = lt_nonan(tool, x, y);
        } else if (cmp_type == 5) { // not-equal
            return NOT(tool, compare(tool, x, y, 2));
        }
    }

    // Negate the comparison output if required
    if (negate_out && tool->party == nsc::ALICE)
        for (int i = 0; i < sz; i++) out[0][i] = (out[0][i] & 1) ? 0 : 1;
    reveal(tool, nsc::ALICE, out[0].data(), 1, 1);
    reveal(tool, nsc::ALICE, out[1].data(), 1, 1);

    // Choose the computed comparison as output if there are no NaNs, otherwise choose 0 as
    // the output.
    std::vector<std::vector<uint8_t>> choices(2);
    choices[0] = std::move(out[0]);
    choices[1] = std::vector<uint8_t>(sz, 0);
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    out[0] = bit_filter(tool, 0, choices, out[1].data(), sz, 1, 1, true, 1); // reuse 'out[0]'
    reveal(tool, nsc::ALICE, out[0].data(), 1, 1);

    // Construct output object
    BoolArray ret(sz);
    for (int i = 0; i < sz; i++) ret.data[i] = out[0][i] & 1;

    return ret;
}


BoolArray LT(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 0);
}
BoolArray GT(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 1);
}
BoolArray EQ(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 2);
}
BoolArray LE(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 3);
}
BoolArray GE(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 4);
}
BoolArray NEQ(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return compare(tool, x, y, 5);
}


F32Array flipsign(NSCtool *tool, const F32Array &x) {
    int sz = x.size;
    F32Array ret = x;
    if (tool->party == nsc::ALICE) {
        for (int i = 0; i < sz; i++) ret.s[i] ^= 1;
    } else {
        ret.is_locally_public = false;
    }
    return ret;
}


F32Array abs(NSCtool *tool, const F32Array &x) {
    int sz = x.size;
    F32Array ret = x;
    memset(ret.s, 0, sz * sizeof(uint8_t));
    return ret;
}


F32Array min(NSCtool *tool, const F32Array &x, const F32Array &y) {
    assert(x.size == y.size);
    int sz = x.size;

    // Computec a vector of NaNs
    uint8_t nan_flag = (tool->party == nsc::ALICE) ? 1 : 0;
    F32Array nan_vec(sz);
    memset(nan_vec.nb, nan_flag, sz * sizeof(uint8_t));

    // Compute x < y and x.nb || y.nb, and concatenate them
    std::vector<std::vector<uint8_t>> out = lt_nonan(tool, x, y);
    for (int i = 0; i < sz; i++) out[0][i] = ((out[1][i] & 1) << 1) | (out[0][i] & 1);

    // Choose the minimum or a NaN according to the flags
    std::vector<F32Array const *> choices = {&y, &x, &nan_vec, &nan_vec};
    tool->setup_rOT_threads(sz, 2, 0, 0, 2);
    return filter(tool, 0, choices, out[0].data(), sz, 2);
}


F32Array max(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return flipsign(tool, min(tool, flipsign(tool, x), flipsign(tool, y)));
}


F32Array arithmetic_output_flags(NSCtool *tool, const std::vector<uint16_t> &ret_e,
    const F32Array &x, const F32Array &y, int op_type,
    const std::vector<uint8_t> *ret_m_eq_0_flag = nullptr) {
    // WARN: This function uses 'fp_op_dir[0]' and 'fp_op_dir[1]'.
    // Compute the flags for the output of the arithmetic operation x @ y, given the result's
    // exponent 'ret_e'. This function returns an 'F32Array' with the correct flags and
    // exponent of the result. 'op_type' indicates if the operation is an addition or
    // subtraction ('op_type==1'), multiplication ('op_type==2') or division ('op_type==3').
    // In the case of an addition or subtraction, a flag indicating if the addition/subtraction
    // of x's and y's mantissas is zero must be provided through the variable
    // 'ret_m_eq_0_flag'. Also, if the operation is an addition/subtraction we assume that
    // x >= y (ignoring flags).
    assert(x.size == y.size);
    assert(1 <= op_type && op_type < 4);
    int sz = x.size;
    if (op_type == 1) assert(ret_m_eq_0_flag != nullptr && ret_m_eq_0_flag->size() == sz);
    uint16_t e_mask = (1 << 9) - 1; // 9 bits in exponent

    // We will compute the NaN/Inf/sign flags of the result. In parallel we also compute
    // flags indicating if the exponent of the result is equal to 0 (mod 128) or 127 (mod 128),
    // the 8th bit of the exponent, and the carry of the exponent's additive share's 8th bit.
    std::vector<uint8_t> ret_e_8b(sz);
    uint16_t bit8_mask = (1 << 8) - 1;
    for (int i = 0; i < sz; i++) {
        ret_e_8b[i] = ret_e[i] & bit8_mask;
    }
    std::vector<uint8_t> flag_info(sz);
    std::vector<uint8_t> *flags_table;
    if (op_type == 1) { // addition or subtraction
        for (int i = 0; i < sz; i++) {
            // Concatenate x's sign bits and inf/nan flags, followed by y's sign bits and
            // inf/nan flags. The bits of x must go first, because the table assumes that the
            // first number is always larger than the second when all flags are off.
            flag_info[i] = ((y.ib[i] & 1) << 5) | ((y.nb[i] & 1) << 4) | ((y.s[i] & 1) << 3) |
                ((x.ib[i] & 1) << 2) | ((x.nb[i] & 1) << 1) | (x.s[i] & 1);
        }
        flags_table = &(tool->tables.add_flags_table);
    } else { // multiplication or division
        for (int i = 0; i < sz; i++) {
            // Concatenate x's zero/inf/nan flags, followed by y's zero/inf/nan flags, and y's
            // sign bit at the end.
            flag_info[i] = ((y.s[i] & 1) << 6) | ((y.ib[i] & 1) << 5) | ((y.nb[i] & 1) << 4) |
                ((y.zb[i] & 1) << 3) | ((x.ib[i] & 1) << 2) | ((x.nb[i] & 1) << 1) |
                (x.zb[i] & 1);
        }
        if (op_type == 2) { // multiplication
            flags_table = &(tool->tables.mul_flags_table);
        } else { // division
            flags_table = &(tool->tables.div_flags_table);
        }
    }
    std::vector<uint8_t> ret_flags, ret_e_carry;
    // We reuse output vars to avoid allocations
    int extra_bit = (op_type == 3) ? 1 : 0;
    tool->setup_rOT_threads(sz, 6+extra_bit, 0, 0, 8);
    tool->set_task(0, 0, [tool, sz, extra_bit, flags_table, &flag_info, &ret_flags
    ](int tt, int tid){
        ret_flags = LUT_private_fun(tool, tt, tid, *flags_table, flag_info.data(),
            sz, 6+extra_bit, 3+extra_bit, 3+extra_bit, true, false);});
    tool->set_task(1, 0, [tool, sz, &ret_e_8b, &ret_e_carry](int tt, int tid){
        ret_e_carry = LUT_private_fun(tool, tt, tid, tool->tables.eq_0_127_b8_carry_table,
            ret_e_8b.data(), sz, 8, 4, 4, false, true);});
    tool->run_tasks();

    // Create output variable and store flags and the exponent.
    F32Array ret = F32Array(sz);
    if (op_type == 1) { // addition or subtraction
        for (int i = 0; i < sz; i++) {
            // The sign of the result is stored in the first bit of 'ret_flags'
            ret.s[i] = ret_flags[i] & 1;
            // Assuming the exponent doesn't over/underflow or takes extreme values, then the
            // result is zero iff the mantissa is zero.
            ret.zb[i] = (*ret_m_eq_0_flag)[i];
        }
    } else if (op_type == 2) { // multiplication
        for (int i = 0; i < sz; i++) {
            // The sign of the result is computed locally by XOR-ing the signs of x and y
            ret.s[i] = x.s[i] ^ y.s[i];
            // The zero flag of the result is stored in the first bit of 'ret_flags'
            ret.zb[i] = ret_flags[i] & 1;
        }
    } else { // division
        for (int i = 0; i < sz; i++) {
            // The sign of the result is computed locally by XOR-ing the signs of x and y.
            // The correct sign of y, taking into account that zeroes are assumed to
            // always have positive sign, is given by the 4th bit of 'ret_flags'.
            ret.s[i] = x.s[i] ^ ((ret_flags[i] >> 3) & 1);
            // The zero flag of the result is stored in the first bit of 'ret_flags'
            ret.zb[i] = ret_flags[i] & 1;
        }
    }
    for (int i = 0; i < sz; i++) {
        uint8_t ret_flags_i = ret_flags[i] >> 1; // start from the 2nd bit
        ret.nb[i] = ret_flags_i & 1;
        ret_flags_i >>= 1;
        ret.ib[i] = ret_flags_i & 1;
        // Truncate the exponent's 9th bit, obtaining an 8-bit additive share, and extend
        // the share to 9 bits again using the carry of the 8th bit.
        ret.e[i] = (ret_e_8b[i] - ((ret_e_carry[i] >> 3) << 8)) & e_mask;
    }
    // We compute the 9th bit of the result's exponent by using the carry of the first 8 bits.
    uint64_t bit3_mask = (1 << 3) - 1;
    for (int i = 0; i < sz; i++) {
        // Compute the 9th bit of the result's exponent and store in the 4th bit of
        // 'ret_e_carry'
        ret_e_carry[i] = ((((ret_e[i] >> 8) + (ret_e_carry[i] >> 3)) & 1) << 3) |
            (ret_e_carry[i] & bit3_mask);
    }
    reveal(tool, nsc::ALICE, ret_flags.data(), 3+extra_bit, 3+extra_bit);
    reveal(tool, nsc::ALICE, ret_e_carry.data(), 4, 4);

    // Compute the Inf and zero flags of the ouput for the special case exponent under/overflow
    // or the exponent taking extreme vaalues.
    for (int i = 0; i < sz; i++) {
        // Concatenate inf and zero flags of the output as computed to this point, flags
        // indicating if the output's exponent is equal to 0 (mod 128) or 127 (mod 128)
        // and the last two bits of the exponent, in that order, all as XOR shares.
        flag_info[i] = (ret_e_carry[i] << 2) | (ret.zb[i] << 1) | ret.ib[i];
    }
    tool->setup_rOT_threads(sz, 6);
    flag_info = LUT_private_fun(tool, 0, 0, tool->tables.op_exp_flags_table, flag_info.data(),
        sz, 6, 2, 2, true, false);
    // Store the flags in the output variable.
    for (int i = 0; i < sz; i++) {
        uint8_t flags_i = flag_info[i];
        ret.ib[i] = flags_i & 1;
        flags_i >>= 1;
        ret.zb[i] = flags_i & 1;
    }
    reveal(tool, nsc::ALICE, flag_info.data(), 2, 2);

    return ret;
}


template <bool get_sum_carryover = false>
std::vector<std::vector<uint64_t>> get_msbet1(NSCtool *tool,
    const std::vector<uint64_t> &ret_m_ext, const std::vector<uint8_t> &msbet1_block_bits) {
    // Compute the 1-indexed position of the MSB that equals 1, and a flag that indicates
    // whether it exists or not (when the mantissa is zero), using XOR shares.
    // If required, we also compute carry-over flags for when the MSBET1 is the 2nd or 3rd
    // leftmost bit of ret_m_ext. This is useful when ret_m_ext is the extended mantissa of a
    // sum, as in that case carryover can only happen on those bits. This is because the maximum
    // value of the mantissa of |x +- y| is 2 - 2^-22 < 2.
    int sz = ret_m_ext.size();
    int m_bits = 24;
    std::vector<uint64_t> rounding_carryover;
    std::vector<uint8_t> block_bits;
    std::pair<std::vector<uint8_t>, int> blocks_data;
    // WARN: input must be split into exactly 4 blocks, and cannot have more than 31 bits
    assert(msbet1_block_bits.size() == 4);
    int n_blocks = 4, c = 0;
    std::vector<int> msbet1_shifts(n_blocks);
    for (int k = 0; k < n_blocks; k++) {
        assert(1 <= msbet1_block_bits[k] && msbet1_block_bits[k] <= 8);
        msbet1_shifts[k] = c;
        c += msbet1_block_bits[k];
    }
    assert(c <= 8*sizeof(uint64_t));
    assert(c <= 31);


    // First we set up the tasks for computing the MSBET1 by blocks. The output mantissa has
    // 'c' bits right now, we divide it into blocks specified by 'msbet1_block_bits'. The
    // posible MSBET1, existence flag and output carry for each input carry are computed.
    std::vector<uint64_t> block_masks(4);
    std::vector<std::vector<uint8_t>> ret_m_ext_blocks(n_blocks);
    for (int k = 0; k < n_blocks; k++) {
        ret_m_ext_blocks[k] = std::vector<uint8_t>(sz);
        // WARN: we require msbet1_block_bits[k] < 64
        block_masks[k] = (1 << msbet1_block_bits[k]) - 1;
    }
    for (int i = 0; i < sz; i++) {
        uint64_t m_ext_i = ret_m_ext[i];
        ret_m_ext_blocks[0][i] = m_ext_i & block_masks[0];
        m_ext_i >>= msbet1_block_bits[0];
        ret_m_ext_blocks[1][i] = m_ext_i & block_masks[1];
        m_ext_i >>= msbet1_block_bits[1];
        ret_m_ext_blocks[2][i] = m_ext_i & block_masks[2];
        m_ext_i >>= msbet1_block_bits[2];
        ret_m_ext_blocks[3][i] = m_ext_i & block_masks[3];
    }
    std::vector<std::vector<uint64_t>> msbet1_blocks = {std::vector<uint64_t>(),
        std::vector<uint64_t>(), std::vector<uint64_t>(), std::vector<uint64_t>()};
    tool->setup_rOT_threads(sz, msbet1_block_bits[0], 0, 0, msbet1_block_bits[1],
        msbet1_block_bits[2], msbet1_block_bits[3]);
    tool->set_task(0, 0, [tool, sz, &msbet1_block_bits, &ret_m_ext_blocks,
    &msbet1_blocks](int tt, int tid){
        // For the first block we know there's no input carry
        msbet1_blocks[0] = LUT_private_fun(tool, tt, tid,
            tool->tables.msbet1_tables[0][msbet1_block_bits[0]-1], ret_m_ext_blocks[0].data(),
            sz, msbet1_block_bits[0], 7, 7, false, true);});
    for (int tid = 0; tid < 2; tid++) {
        tool->set_task(1, tid, [tool, sz, &msbet1_shifts, &ret_m_ext_blocks,
        &msbet1_block_bits, &msbet1_blocks](int tt, int tid){
            msbet1_blocks[tid+1] = LUT_private_fun(tool, tt, tid,
                tool->tables.msbet1_tables[msbet1_shifts[tid+1]][msbet1_block_bits[tid+1]-1],
                ret_m_ext_blocks[tid+1].data(), sz, msbet1_block_bits[tid+1], 14, 14,
                false, true);});
    }
    tool->set_task(1, 2, [tool, sz, &msbet1_shifts, &ret_m_ext_blocks, &msbet1_block_bits,
    &msbet1_blocks](int tt, int tid){
            // For the final block we don't need the output carries, so we can save 2 bits.
            msbet1_blocks[3] = LUT_private_fun(tool, tt, tid,
                tool->tables.msbet1_final_tables[msbet1_shifts[3]][msbet1_block_bits[3]-1],
                ret_m_ext_blocks[3].data(), sz, msbet1_block_bits[3], 12, 12, false, false);});
    tool->run_tasks();


    // Next we take each possible carry bit from the first 3 block to compute their correct
    // carry bits as XOR shares.
    std::vector<uint8_t> carry_bits_merged(sz);
    for (int i = 0; i < sz; i++) {
    carry_bits_merged[i] = (((msbet1_blocks[2][i] >> 13) & 1) << 4) |
        (((msbet1_blocks[2][i] >> 6) & 1) << 3) | (((msbet1_blocks[1][i] >> 13) & 1) << 2) |
        (((msbet1_blocks[1][i] >> 6) & 1) << 1) | ((msbet1_blocks[0][i] >> 6) & 1);
    }
    // The 3rd bit is the carry bit of the first block, which we already know so we don't need
    // to compute it again. Thus, we only take the first 2 bits of the LUT output.
    // In parallel, if required, we compute carry-over flags for when the MSBET1 is the 2nd or
    // 3rd leftmost bit of ret_m_ext.
    std::vector<uint64_t> carry_bits_final;
    tool->setup_rOT_threads(sz, 0, 0, 5);
    tool->set_task(0, 2, [tool, sz, &carry_bits_merged, &carry_bits_final](int tt, int tid){
        carry_bits_final = LUT_private_fun(tool, tt, tid,
            tool->tables.block_carry_bit_tables[3-1], carry_bits_merged.data(),
            sz, 5, 2, 2, true, false);});

    if (get_sum_carryover) {
        // Compute carry-over flags as the leftmost bit of the corresponding rounded and
        // shifted mantissa. Rounding is performed by adding half ULP and then truncating.
        rounding_carryover = std::vector<uint64_t>(2*sz);
        uint64_t half_ulp = (tool->party == nsc::ALICE) ? 1 : 0;
        for (int i = 0; i < sz; i++)
            rounding_carryover[i] = ((ret_m_ext[i] + half_ulp) << 1);
        for (int i = 0; i < sz; i++)
            rounding_carryover[sz+i] = (ret_m_ext[i] + (half_ulp << 1));
        // Truncate 25 bits to get the carry-over flags. We do truncation by blocks first. This
        // also executes the parallel tasks.
        block_bits = {7, 6, 6, 6};
        blocks_data = truncate_bits_blocks(tool, rounding_carryover.data(), 2*sz, m_bits+2,
            block_bits);
    } else {
        tool->run_tasks(); // Run the tasks
        // Thread [0][0] was not used, so we must update the round counter manually.
        tool->rounds_total += nsc::OT_ROUNDS;
    }


    // Now we use the carry bits to compute the correct MSBET1 of each block, with
    // existence flags.
    tool->setup_rOT_threads(sz, 1, 1, 1, 1, 1, 1);
    int tid_max = n_blocks - 1;
    assert(tid_max <= 3);
    for (int tid = 0; tid < tid_max; tid++) {
        tool->set_task(2, tid, [tool, sz, &carry_bits_final, &msbet1_blocks](int tt, int tid){
            uint64_t bit6_mask = (1 << 6) - 1;
            std::vector<uint8_t> carry_bit_vec(sz);
            std::vector<std::vector<uint64_t>> msbet1_block_choices = {
                std::vector<uint64_t>(sz), std::vector<uint64_t>(sz)};
            // Recall that the final MSBET1 block doesn't have the output carries, so for that
            // block we only skip 6 bits to get the second choice. For the other blocks we
            // need to skip 7 bits instead.
            int ch1_pos = (tid == 2) ? 6 : 7;
            for (int i = 0; i < sz; i++) {
                if (tid == 0) {
                    carry_bit_vec[i] = (msbet1_blocks[0][i] >> 6) & 1; // 1st block carry
                } else {
                    // Recall that the carry bits given by "carry_bits_final" are in reverse
                    // order!
                    carry_bit_vec[i] = (carry_bits_final[i] >> (2 - tid)) & 1;
                }
                msbet1_block_choices[0][i] = msbet1_blocks[tid+1][i] & bit6_mask;
                msbet1_block_choices[1][i] = (msbet1_blocks[tid+1][i] >> ch1_pos) & bit6_mask;
            }
            msbet1_blocks[tid+1] = bit_filter(tool, tid, msbet1_block_choices,
                carry_bit_vec.data(), sz, 1, 6, true, 6);
        });
    }
    tool->run_tasks();


    // Use the existence flags of the three leftmost blocks (blocks 2, 3 and 4) to compute the
    // correct MSBET1 of the whole mantissa, using XOR shares.
    // In parallel, if required, we finish truncating 'rounding_carryover'.
    std::vector<uint8_t> exist_flags(sz);
    for (int i = 0; i < sz; i++) {
        exist_flags[i] = (((msbet1_blocks[3][i] >> 5) & 1) << 2) |
            (((msbet1_blocks[2][i] >> 5) & 1) << 1) | ((msbet1_blocks[1][i] >> 5) & 1);
    }
    std::vector<std::vector<uint64_t> const *> msbet1_choices(8);
    for (uint8_t k = 0; k < 8; k++) {
        // A block contains the MSBET1 of the whole string iff all the blocks to the left
        // are zero, in which case the existence flags are also zero. If all three of the
        // leftmost blocks are zero then we select the first block. So basically the index is
        // the MSBET1 of the string formed by the existence flags.
        uint8_t ind = tool->tables.msbet1_public_table[k];
        msbet1_choices[k] = &(msbet1_blocks[ind]);
    }
    tool->setup_rOT_threads(sz, 3, 0, 0, 3);
    tool->set_task(2, 0, [tool, sz, &msbet1_choices, &exist_flags, &msbet1_blocks
    ](int tt, int tid){
        msbet1_blocks[0] = bit_filter(tool, tid, msbet1_choices, exist_flags.data(),
            sz, 3, 6, true, 6);});
    if (get_sum_carryover) {
        tool->setup_rOT_threads(2*sz, 0, 0, 0, 0, 2*block_bits.size()-1);
        tool->set_task(1, 1, [tool, sz, m_bits, &rounding_carryover, &block_bits, &blocks_data
        ](int tt, int tid){
            truncate_bits_final(tool, tt, tid, rounding_carryover.data(), 2*sz, m_bits+2,
                block_bits.size(), m_bits+1, blocks_data.first, rounding_carryover.data());});
    }
    tool->run_tasks();
    reveal(tool, nsc::ALICE, msbet1_blocks[0].data(), 6, 6);

    if (get_sum_carryover) {
        // Carry-over occurs when the last bit after truncation is zero. We thus invert the bit
        // to get a carry-over flag.
        if (tool->party == nsc::ALICE) {
            for (int i = 0; i < sz; i++) rounding_carryover[i] ^= 1;
            for (int i = 0; i < sz; i++) rounding_carryover[sz+i] ^= 1;
        }
        reveal(tool, nsc::ALICE, rounding_carryover.data(), 1, 1);
        reveal(tool, nsc::ALICE, rounding_carryover.data()+sz, 1, 1);

        return {msbet1_blocks[0], rounding_carryover};
    } else return {msbet1_blocks[0]};
}


F32Array add(NSCtool *tool, const F32Array &x_, const F32Array &y_) {
    assert(x_.size == y_.size);
    int sz = x_.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in exponent
    // TODO: verify that every truncation operation uses carry bit shares of the same length
    // as the truncated mantissa

    // // This is a dummy test for profiling
    // std::vector<uint64_t> out = LUT_private_fun(tool, 0, 0,
    //     tool->tables.carry_bit_tables[8-1], x_.s, sz, 8, 1, 0);
    // return x_;


    // Compute flags for determining the maximum between x_ and y_ (ignoring the zero/inf/nan
    // flags and signs), along with the exponent difference limited to 5 bits, both as a
    // positive and negative number.
    std::vector<std::vector<uint8_t>> max_flags_out = max_flags<true,true>(tool, x_, y_);


    // Compute the shift absolute value using the sign shares. In parallel compute x and y as
    // the maximum and minimum of x_ and y_ by (ignoring the zero/inf/nan flags), by using the
    // max flags. By making the filter handle the different cases of the max flags we save one
    // round (but we have more comm. bits).
    std::vector<F32Array> max_choices(8), min_choices(8);
    for (uint8_t k = 0; k < 8; k++) {
        bool m_diff_sign = k & 1;
        bool exp_diff_is_zero = (k >> 1) & 1;
        bool exp_diff_sign = (k >> 2) & 1;
        if ((!exp_diff_is_zero && !exp_diff_sign) || (exp_diff_is_zero && !m_diff_sign)) {
            // x >= y
            max_choices[k] = x_;
            min_choices[k] = y_;
        } else {
            // x < y
            max_choices[k] = y_;
            min_choices[k] = x_;
        }
    }
    std::vector<std::vector<uint8_t>> pn_shifts(2);
    pn_shifts[0] = std::move(max_flags_out[1]);
    pn_shifts[1] = std::move(max_flags_out[2]);
    std::vector<uint8_t> shifts(sz), shift_choices(sz);
    for (int i = 0; i < sz; i++) shift_choices[i] = (max_flags_out[0][i] >> 2) & 1;
    F32Array x, y;
    tool->setup_rOT_threads(sz, 1, 3, 3, 1, 3, 3);
    tool->set_task(2, 0, [tool, sz, &pn_shifts, &shift_choices, &shifts](int tt, int tid){
        // only 5 return bits, so the 6th bit of 'p_shifts' and 'n_shifts' don't matter
        shifts = bit_filter(tool, tid, pn_shifts, shift_choices.data(), sz, 1, 5, true, 5);});
    tool->set_task(2, 1, [tool, sz, &max_choices, &max_flags_out, &x](int tt, int tid){
        x = filter(tool, tid, max_choices, max_flags_out[0].data(), sz, 3);});
    tool->set_task(2, 2, [tool, sz, &min_choices, &max_flags_out, &y](int tt, int tid){
        y = filter(tool, tid, min_choices, max_flags_out[0].data(), sz, 3);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, shifts.data(), 5, 5);
    reveal(tool, nsc::ALICE, x);
    reveal(tool, nsc::ALICE, y);


    // Extend carry bits of the mantissa's shares for x and y
    std::vector<uint64_t> x_m_ext, y_m_ext;
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    std::vector<std::vector<uint64_t>> m_ext = fast_carry_ext(tool, 2, 0, sz, x.m, m_bits, 1,
        true, y.m, m_bits, m_bits+1, true);
    x_m_ext = std::move(m_ext[0]);
    y_m_ext = std::move(m_ext[1]);

    // Add extra bits to the right of x's mantissa to make place for the sum
    for (int i = 0; i < sz; i++) x_m_ext[i] <<= m_bits;
    int m_ext_bits = 2*m_bits + 1; // 49
    uint64_t m_ext_mask = (m_ext_bits == sizeof(uint64_t)) ? -1 :
        ((uint64_t(1) << m_ext_bits) - 1);
    reveal(tool, nsc::ALICE, x_m_ext.data(), m_ext_bits, 0);
    reveal(tool, nsc::ALICE, y_m_ext.data(), m_ext_bits, 0);


    // Compute all possible shifts and choose the correct one
    // First we compute a flag indicating whether x and y have different signs or not, and
    // we concatenate it to the shift value. We can do this because both variables use XOR
    // shares.
    uint64_t bit5_mask = (1 << 5) - 1;
    for (int i = 0; i < sz; i++) {
        // The "not equal" operator for 1-bit variables is equal to the XOR operator
        shifts[i] = (((x.s[i] ^ y.s[i]) & 1) << 5) | (shifts[i] & bit5_mask);
    }
    // Next we build the list of choices according to the input sign and shift
    int kmax = (1 << 5);
    std::vector<std::vector<uint64_t>> y_m_ext_shifts(2*kmax);
    for (int k = 0; k < kmax; k++) {
        // Shifts for where x and y have the same sign
        y_m_ext_shifts[k] = std::vector<uint64_t>(sz);
        // Shifts for where x and y have different signs
        y_m_ext_shifts[kmax+k] = std::vector<uint64_t>(sz);
        for (int i = 0; i < sz; i++) {
            if (k <= m_bits) {
                y_m_ext_shifts[k][i] = (y_m_ext[i] << (m_bits - k));
                // When x and y have different signs whe use the negative of y's mantissa
                y_m_ext_shifts[kmax+k][i] = -y_m_ext_shifts[k][i];
            } else {
                // This shift is so large that x remains unchanged after rounding, so we can
                // just set y's mantissa to zero.
                y_m_ext_shifts[k][i] = 0;
                y_m_ext_shifts[kmax+k][i] = 0;
            }
        }
    }
    // Then we just do the thing
    std::vector<uint64_t> y_m_shifted(sz);
    tool->setup_rOT_threads(sz, 6, 0, 0, 6);
    y_m_shifted = bit_filter(tool, 0, y_m_ext_shifts, shifts.data(),
        sz, 6, m_ext_bits, true, 0);
    reveal(tool, nsc::ALICE, y_m_shifted.data(), m_ext_bits, 0);


    // Sum the extended mantissas
    std::vector<uint64_t> ret_m_ext(sz);
    for (int i = 0; i < sz; i++) {
        ret_m_ext[i] = (x_m_ext[i] + y_m_shifted[i]) & m_ext_mask;
    }
    reveal(tool, nsc::ALICE, ret_m_ext.data(), m_ext_bits, 0);


    // Notice that if the shift distance between x.m and y.m is more than 1, then the MSBET1 of
    // ret_m_ext will be in the 3 leftmost bits. This means that we need at most 27 bits to
    // round ret_m_ext correctly.
    // Truncate the first 22 mantissa bits.
    // TODO: choose block sizes that minimize comm. bits.
    // std::vector<uint8_t> block_bits = {6, 6, 5, 5}; // less computing, but more comm. bytes
    std::vector<uint8_t> block_bits = {8, 7, 7};
    truncate_bits_inplace(tool, ret_m_ext.data(), sz, m_ext_bits, block_bits, ret_m_ext.data());
    m_ext_bits -= 22;
    m_ext_mask = (uint64_t(1) << m_ext_bits) - 1;


    // Compute the 1-indexed position of the MSB that equals 1, and a flag that indicates
    // whether it exists or not (when the mantissa is zero), using XOR shares. If the MSBET1
    // does not exists then the returned position will be zero.
    // In parallel we compute carry-over flags for when the MSBET1 is the 2nd or 3rd leftmost
    // bit of ret_m_ext. We remark that carryover cannot happen if the MSBET1 is the leftmost
    // bit of ret_m_ext, as the maximum value of the mantissa of |x +- y| is 2 - 2^-22 < 2.
    block_bits = {7, 7, 7, 6};
    auto out = get_msbet1<true>(tool, ret_m_ext, block_bits);
    std::vector<uint64_t> msbet1 = std::move(out[0]);
    std::vector<uint64_t> rounding_carryover = std::move(out[1]);


    // Shift the extended mantissa so that the MSBET1 is in the 27th bit
    // Recall that "m_ext_bits=27", so "m_ext_mask" is a 27-bit mask.
    kmax = m_ext_bits + 1;
    std::vector<std::vector<uint64_t>> m_ext_choices(kmax);
    uint64_t half_ulp = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int k = 0; k < kmax; k++) {
        m_ext_choices[k] = std::vector<uint64_t>(sz);
        if (k == 0){
            // The mantissa is zero, but the 27th bit must be identically 1, so we set that bit
            // to 1 and the rest to zero.
            uint64_t m_ext_i = (tool->party == nsc::ALICE) ?
                (uint64_t(1) << (m_ext_bits-1)) : 0;
            for (int i = 0; i < sz; i++) m_ext_choices[k][i] = m_ext_i;
        } else if (k >= 25) {
            // Add half ULP so that we get the correctly rounded mantissa after truncation
            for (int i = 0; i < sz; i++) {
                m_ext_choices[k][i] = ((ret_m_ext[i] << (m_ext_bits - k)) +
                    (half_ulp << 2)) & m_ext_mask;
            }
            if (k == 25) { // add carry-over flag
                for (int i = 0; i < sz; i++)
                    m_ext_choices[k][i] |= (rounding_carryover[i] & 1) << m_ext_bits;
            } else if (k == 26) { // add carry-over flag
                for (int i = 0; i < sz; i++)
                    m_ext_choices[k][i] |= (rounding_carryover[sz+i] & 1) << m_ext_bits;
            }
        } else {
            for (int i = 0; i < sz; i++)
                m_ext_choices[k][i] = (ret_m_ext[i] << (m_ext_bits - k)) & m_ext_mask;
        }
    }
    std::vector<std::vector<uint8_t>> flag_info = {std::vector<uint8_t>(sz),
        std::vector<uint8_t>(sz)};
    for (int i = 0; i < sz; i++) {
        shifts[i] = msbet1[i] & bit5_mask; // XOR share
        // Concatenate flags in place to avoid declaring new variables.
        flag_info[0][i] = ((x.zb[i] & 1) << 2) | ((x.ib[i] & 1) << 1) | (x.nb[i] & 1);
        flag_info[1][i] = ((y.zb[i] & 1) << 2) | ((y.ib[i] & 1) << 1) | (y.nb[i] & 1);
    }
    // We choose the correct shift among all possibilities (as additive shares), and in
    // parallel we convert the XOR shares of the shift amount to 9-bit additive shares.
    // We also compute flags for whether x and y are zero
    // TODO: Implement LUTs and filters with less than 2^N choices (the LUT for the shifts in
    // this) only has 28 possible choices instead of 2^5=32.
    std::vector<uint64_t> shifts_ext;
    std::vector<uint8_t> is_zero_x, is_zero_y;
    tool->setup_rOT_threads(sz, 5, 5, 3, 5, 3);
    tool->set_task(2, 0, [tool, sz, m_ext_bits, &m_ext_choices, &shifts, &ret_m_ext
    ](int tt, int tid){
        ret_m_ext = bit_filter(tool, tid, m_ext_choices, shifts.data(),
            sz, 5, m_ext_bits+1, true, 0, m_ext_bits);});
    tool->set_task(0, 1, [tool, sz, &shifts, &shifts_ext](int tt, int tid){
        shifts_ext = LUT_private_fun(tool, tt, tid, tool->tables.identity_table,
            shifts.data(), sz, 5, 9, 0, true, false);});
    tool->set_task(0, 2, [tool, sz, &flag_info, &is_zero_x](int tt, int tid){
        is_zero_x = LUT_private_fun(tool, tt, tid, tool->tables.is_zero_table,
            flag_info[0].data(), sz, 3, 1, 1, true, false);});
    tool->set_task(1, 1, [tool, sz, &flag_info, &is_zero_y](int tt, int tid){
        is_zero_y = LUT_private_fun(tool, tt, tid, tool->tables.is_zero_table,
            flag_info[1].data(), sz, 3, 1, 1, true, false);});
    tool->run_tasks();
    // Get carry-over flag from ret_m_ext
    std::vector<uint8_t> carryover_flag(sz);
    for (int i = 0; i < sz; i++) carryover_flag[i] = (ret_m_ext[i] >> m_ext_bits) & 1;
    reveal(tool, nsc::ALICE, ret_m_ext.data(), m_ext_bits, 0);
    reveal(tool, nsc::ALICE, carryover_flag.data(), 1, 1);
    reveal(tool, nsc::ALICE, shifts_ext.data(), 9, 0);
    reveal(tool, nsc::ALICE, is_zero_x.data(), 1, 1);
    reveal(tool, nsc::ALICE, is_zero_y.data(), 1, 1);


    // Compute the output exponents using the shifts. Before computing the MSBET1 the binary
    // point was between the 26th and 25th bit of the mantissa. The distance between the MSBET1
    // and the 26th bit must be added to the exponent of x to get the output exponent.
    std::vector<uint16_t> ret_e(sz);
    for (int i = 0; i < sz; i++) {
        uint16_t shift_i = (tool->party == nsc::ALICE) ? shifts_ext[i] - 26 : shifts_ext[i];
        ret_e[i] = (x.e[i] + shift_i) & e_mask;
    }
    reveal(tool, nsc::ALICE, ret_e.data(), 9, 0);


    // If the carry-over flag is true, we must add 1 to the output exponent, and change the
    // extended mantissa to 2^26. We perform a filter for the mantissa and compute a 9-bit
    // additive share of the carry-over flag, which is added to the output exponent.
    m_ext_choices = std::vector<std::vector<uint64_t>>(2); // reuse var
    m_ext_choices[0] = std::move(ret_m_ext);
    m_ext_choices[1] = std::vector<uint64_t>(sz);
    for (int i = 0; i < sz; i++) {
        m_ext_choices[1][i] = (tool->party == nsc::ALICE) ?
            (uint64_t(1) << (m_ext_bits-1)) : 0;
    }
    tool->setup_rOT_threads(sz, 1, 1, 0, 1);
    tool->set_task(2, 0, [tool, sz, m_ext_bits, &m_ext_choices, &carryover_flag, &ret_m_ext
    ](int tt, int tid){
        ret_m_ext = bit_filter(tool, tid, m_ext_choices, carryover_flag.data(),
            sz, 1, m_ext_bits, true, 0);});
    tool->set_task(0, 1, [tool, sz, &carryover_flag, &shifts_ext](int tt, int tid){
        // reuse 'shifts_ext' to reduce allocations
        shifts_ext = LUT_private_fun(tool, tt, tid, tool->tables.identity_table,
            carryover_flag.data(), sz, 1, 9, 0, true, false);});
    tool->run_tasks();
    // Add 1 or 0 the output exponent, according to the carry-over flag.
    for (int i = 0; i < sz; i++) ret_e[i] = (ret_e[i] + shifts_ext[i]) & e_mask;
    reveal(tool, nsc::ALICE, ret_m_ext.data(), m_ext_bits, 0);
    reveal(tool, nsc::ALICE, ret_e.data(), 9, 0);


    // Compute a flag indicating if the mantissa of the result is zero. This is basically the
    // existence flag of the MSBET1 flipped.
    std::vector<uint8_t> ret_m_eq_0_flag(sz);
    uint8_t flip_bit = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int i = 0; i < sz; i++) {
        ret_m_eq_0_flag[i] = (msbet1[i] >> 5) & 1;
        ret_m_eq_0_flag[i] ^= flip_bit;
    }
    reveal(tool, nsc::ALICE, ret_m_eq_0_flag.data(), 1, 1);


    // Truncate the first 3 mantissa bits. To do this we need to correct the additive shares
    // by adding the appropriate carry bit. In parallel we compute the flags of the result and
    // store its exponent.
    uint64_t bit3_mask = (1 << 3) - 1;
    std::vector<uint8_t>ret_m_ext_block(sz);
    for (int i = 0; i < sz; i++) {
        ret_m_ext_block[i] = ret_m_ext[i] & bit3_mask;
    }
    std::vector<uint64_t> carry_bits;
    tool->setup_rOT_threads(sz, 0, 0, 3);
    tool->set_task(0, 2, [tool, sz, m_ext_bits, &ret_m_ext_block, &carry_bits
    ](int tt, int tid){
        carry_bits = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[3-1],
            ret_m_ext_block.data(), sz, 3, m_ext_bits-3, 0, false, true);});
    // The flags function already calls 'run_tasks()', so we don't have to do it.
    F32Array ret = arithmetic_output_flags(tool, ret_e, x, y, 1, &ret_m_eq_0_flag);
    // Here we truncate and correct the mantissa shares. Notice that the 24th bit of the
    // mantissa will be identically 1.
    m_ext_bits -= 3;
    m_ext_mask = (uint64_t(1) << m_ext_bits) - 1;
    for (int i = 0; i < sz; i++) {
        ret.m[i] = ((ret_m_ext[i] >> 3) + carry_bits[i]) & m_ext_mask;
    }
    reveal(tool, nsc::ALICE, ret);


    // Now we handle the special case where one of the inputs is zero. If this happens then
    // the result must be the other input identically.
    std::vector<F32Array> ret_choices(4);
    for (int k = 0; k < 4; k++) {
        uint8_t x_zb = k & 1;
        uint8_t y_zb = (k >> 1) & 1;
        if (y_zb == 1) {
            // y is zero, so the output is identically x
            ret_choices[k] = x;
        } else if (x_zb == 1) {
            // x is zero, so the output is identically y
            ret_choices[k] = y;
        } else {
            // Both x and y are non-zero, so the output is the computed sum
            ret_choices[k] = ret;
        }
    }
    std::vector<uint8_t> xy_zb(sz);
    for (int i = 0; i < sz; i++) {
        // Concatenate x and y's independent zero flags
        xy_zb[i] = ((is_zero_y[i] & 1) << 1) | (is_zero_x[i] & 1);
    }
    tool->setup_rOT_threads(sz, 2, 0, 0, 2);
    ret = filter(tool, 0, ret_choices, xy_zb.data(), sz, 2);
    reveal(tool, nsc::ALICE, ret);

    return ret; // Return result (finally, ffs)
}


F32Array sub(NSCtool *tool, const F32Array &x, const F32Array &y) {
    return std::move(add(tool, x, flipsign(tool, y)));
}


template<typename TO, typename TI>
inline std::vector<TO> mantissa_square(NSCtool *tool, int tid, const TI *x, int sz,
    uint8_t field_bits, uint8_t x_bits = 0, bool xlb_is_1 = true) {
    return std::move(mantissa_mul<TO,TI,TI,true>(tool, tid, x, x, sz, field_bits, x_bits,
        xlb_is_1));
}


inline void setup_rOT_square(NSCtool *tool, int tid, int sz, uint8_t field_bits,
    uint8_t x_bits = 0) {
    setup_rOT_mul<true>(tool, tid, sz, field_bits, x_bits, x_bits);
}


F32Array shift_mantissa_inplace(NSCtool *tool, const F32Array *x, const F32Array *y,
    std::vector<uint64_t> &ret_m, std::vector<uint16_t> &ret_exp, int op_type){
    assert(op_type == 2 || op_type == 3); // only mult. or div.
    int sz = ret_m.size();
    int m_bits = 24, e_bits = 9;
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent

    // We know that the MSBET1 is either in the 25th or 26th bit of the extended mantissa, so we
    // have two possible mantissas to choose from. For the first case we just drop the leftmost
    // bit and do a 1-bit rounding, and for the second case we need to do 2-bit rounding. First
    // we will compute the roundings, which is done by adding half ULP and then truncating.
    std::vector<std::vector<uint8_t>> ret_m_b1and2 = {std::vector<uint8_t>(sz),
        std::vector<uint8_t>(sz)};
    std::vector<std::vector<uint64_t>> ret_m_carry(2);
    uint64_t bit2_mask = (uint64_t(1) << 2) - 1;
    uint64_t half_ulp = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int i = 0; i < sz; i++) {
        ret_m_b1and2[0][i] = (ret_m[i] + half_ulp) & 1;
        ret_m_b1and2[1][i] = (ret_m[i] + (half_ulp << 1)) & bit2_mask;
    }
    tool->setup_rOT_threads(sz, 0, 0, 1, 0, 0, 2);
    tool->set_task(0, 2, [tool, sz, m_bits, &ret_m_b1and2, &ret_m_carry](int tt, int tid){
        ret_m_carry[0] = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[1-1],
            ret_m_b1and2[0].data(), sz, 1, m_bits, 0, false, true);});
    tool->set_task(1, 2, [tool, sz, m_bits, &ret_m_b1and2, &ret_m_carry](int tt, int tid){
        ret_m_carry[1] = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[2-1],
            ret_m_b1and2[1].data(), sz, 2, m_bits, 0, false, true);});
    // In parallel we compute a shift flag by truncating 25 bits out of 'ret_m', and we compute
    // a carry-over flag for the case when the MSBET1 is on the 25th bit of the mantissa. We do
    // this by rounding the 1st bit, shifting the mantissa 1 bit left and then truncating 25
    // bits. If the MSBET1 is in the 25th bit and carry-over happens, then the remaining bit
    // after truncation will be 0. Thus the carry-over flag is obtained by flipping this bit.
    // Notice that x.m*y.m <= 4 - 2^-21 + 2^-46 and 2*x.m/y.m <= 4 - 2^-22. For either
    // multiplication or division, carry-over cannot happen if the MSBET1 is on the 26th bit of
    // the mantissa. Thus we only need to check for carry-over for the case when the MSBET1 is
    // on the 25th bit of the mantissa.
    ret_m.resize(2*sz);
    for (int i = 0; i < sz; i++) {
        // Rounding is equivalent to adding half ULP and truncating
        ret_m[sz+i] = ((ret_m[i] + half_ulp) << 1);
    }
    std::vector<uint8_t> choice_vector(2*sz);
    std::vector<uint8_t> block_bits = {7, 6, 6, 6};
    // The trucation function already calls 'run_tasks()', so we don't have to do it (it is
    // important that the vector sizes match though).
    truncate_bits_inplace(tool, ret_m.data(), 2*sz, 26, block_bits, choice_vector.data());

    // Concatenate shift flag (1st bit) and carry-over flag (2nd bit)
    uint8_t flip_share = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int i = 0; i < sz; i++) {
        // Compute carry-over flag by flipping the bit store in 'choice_vector[sz+i]'.
        uint8_t carryover_flag = (choice_vector[sz+i] & 1) ^ flip_share;
        choice_vector[i] = (carryover_flag << 1) | (choice_vector[i] & 1);
    }
    reveal(tool, nsc::ALICE, choice_vector.data(), 2, 2);

    // Next we use a filter to choose the correct 24-bit mantissa of the product. In parallel
    // we will compute a 9-bit additive share of the shift amount to be added to the output
    // exponent. The shift either 1 or 0, and is 1 iff at least one of the 2 bits of
    // 'choice_vector' is 1. That is, the shift amount is equal to the logical-or of the 2 bits
    // in 'choice_vector'.
    std::vector<uint64_t> shifts;
    // TODO: Avoid extra allocation on vector init. (use 'shifts' instead of 'shifts(sz)', for
    // example, on init. whenever possible.
    std::vector<std::vector<uint64_t>> m_ext_choices(4);
    // Reuse 'ret_m_carry' to avoid allocations
    m_ext_choices[0] = std::move(ret_m_carry[0]);
    m_ext_choices[1] = std::move(ret_m_carry[1]);
    m_ext_choices[2] = std::vector<uint64_t>(sz);
    m_ext_choices[3] = std::vector<uint64_t>(sz);
    // The 1st choice of the filter is the result of rouding the first bit. The 2st choice of
    // the filter is the result of rouding the first 2 bits. We do this by adding half ULP and
    // then truncating. The 3rd choice of the filter is the case when the MSBET1 is in the 25th
    // bit and there is carryover, so the mantissa is simply 2^23. The 4th choice of the filter
    // is the same as the 2nd choice (the MSBET1 is in the 26th bit).
    for (int i = 0; i < sz; i++) {
        m_ext_choices[0][i] += ((ret_m[i] + half_ulp) >> 1);
        m_ext_choices[1][i] += ((ret_m[i] + (half_ulp << 1)) >> 2);
        m_ext_choices[2][i] = (tool->party == nsc::ALICE) ? (1 << 23) : 0;
        m_ext_choices[3][i] = m_ext_choices[1][i];
    }
    reveal(tool, nsc::ALICE, m_ext_choices[0].data(), m_bits, 0);
    reveal(tool, nsc::ALICE, m_ext_choices[1].data(), m_bits, 0);
    tool->setup_rOT_threads(sz, 2, 0, 0, 2, 2);
    tool->set_task(2, 0, [tool, sz, m_bits, &ret_m, &m_ext_choices, &choice_vector
    ](int tt, int tid){
        ret_m = bit_filter(tool, tid, m_ext_choices, choice_vector.data(),
            sz, 2, m_bits, true, 0);});
    tool->set_task(1, 1, [tool, sz, &choice_vector, &shifts](int tt, int tid){
        shifts = LUT_private_fun(tool, tt, tid, tool->tables.or_table_64, choice_vector.data(),
            sz, 2, 9, 0, true, false);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, ret_m.data(), m_bits, 0);
    reveal(tool, nsc::ALICE, shifts.data(), e_bits, 0);

    // Add shift to the output exponent
    for (int i = 0; i < sz; i++) ret_exp[i] = (ret_exp[i] + shifts[i]) & e_mask;
    reveal(tool, nsc::ALICE, ret_exp.data(), 9, 0);

    // Compute the exponent and the flags of the result
    F32Array ret;
    ret = arithmetic_output_flags(tool, ret_exp, *x, *y, op_type);

    // Store mantissa of the result
    for (int i = 0; i < sz; i++) ret.m[i] = (uint32_t)(ret_m[i] & m_mask);

    return std::move(ret);
}


template<uint8_t n_blocks_, typename TO, typename TX, typename TY, bool do_square = false>
std::vector<TO> mantissa_mul_blocks(NSCtool *tool, const TX *x, const TY *y, int sz,
    uint8_t field_bits, uint8_t x_bits = 0, bool xlb_is_1 = true, uint8_t y_bits = 0,
    bool ylb_is_1 = true) {
    constexpr uint8_t n_blocks = n_blocks_; // useful for enforcing less blocks in testing
    static_assert(1 <= n_blocks && n_blocks <= 3);
    int block = (sz < n_blocks) ? 0 : sz/n_blocks;
    std::vector<uint64_t> ret_m, ret_m_b1 = {}, ret_m_b2 = {};
    setup_rOT_mul<do_square>(tool, 0, sz-(n_blocks-1)*block, field_bits, x_bits, y_bits);
    tool->set_task(2, 0, [tool, sz, block, field_bits, x_bits, xlb_is_1, y_bits, ylb_is_1,
    x, y, &ret_m](int tt, int tid){
        ret_m = mantissa_mul<TO,TX,TY,do_square>(tool, tid, x, y, sz-(n_blocks-1)*block,
            field_bits, x_bits, xlb_is_1, y_bits, ylb_is_1);});
    if constexpr(n_blocks > 1) if (block > 0) {
        setup_rOT_mul<do_square>(tool, 1, block, field_bits, x_bits, y_bits);
        tool->set_task(2, 1, [tool, sz, block, field_bits, x_bits, xlb_is_1, y_bits, ylb_is_1,
        x, y, &ret_m_b1](int tt, int tid){
            ret_m_b1 = mantissa_mul<TO,TX,TY,do_square>(tool, tid,
                &(x[sz-(n_blocks-1)*block]), &(y[sz-(n_blocks-1)*block]), block, field_bits,
                x_bits, xlb_is_1, y_bits, ylb_is_1);});
        if constexpr(n_blocks > 2) {
            setup_rOT_mul<do_square>(tool, 2, block, field_bits, x_bits, y_bits);
            tool->set_task(2, 2, [tool, sz, block, field_bits, x_bits, xlb_is_1, y_bits,
            ylb_is_1, x, y, &ret_m_b2](int tt, int tid){
                ret_m_b2 = mantissa_mul<TO,TX,TY,do_square>(tool, tid,
                    &(x[sz-(n_blocks-2)*block]), &(y[sz-(n_blocks-2)*block]), block,
                    field_bits, x_bits, xlb_is_1, y_bits, ylb_is_1);});
        }
    }
    tool->run_tasks();
    if constexpr(n_blocks > 1) {
        ret_m.reserve(sz);
        ret_m.insert(ret_m.end(), ret_m_b1.begin(), ret_m_b1.end());
        if constexpr(n_blocks > 2) ret_m.insert(ret_m.end(), ret_m_b2.begin(), ret_m_b2.end());
    }
    assert(ret_m.size() == sz);
    reveal(tool, nsc::ALICE, ret_m.data(), field_bits, 0);
    return ret_m;
}


template<uint8_t n_blocks, typename TO, typename TX>
std::vector<TO> mantissa_square_blocks(NSCtool *tool, const TX *x, int sz, uint8_t field_bits,
    uint8_t x_bits = 0, bool xlb_is_1 = true){
    return mantissa_mul_blocks<n_blocks,TO,TX,TX,true>(tool, x, x, sz, field_bits, x_bits,
        xlb_is_1, x_bits, xlb_is_1);
}


template<bool do_square>
F32Array mul(NSCtool *tool, const F32Array &x, const F32Array &y) {
    // Compute the floating point product x*y. If 'do_square == true' compute the square x*x
    // instead.
    if (!do_square) assert(x.size == y.size);
    int sz = x.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent

    // Compute the sum of exponents (recall that exponent are shifted by 127).
    std::vector<uint16_t> exp_sum(sz);
    for (int i = 0; i < sz; i++) {
        exp_sum[i] = x.e[i];
        exp_sum[i] += (do_square) ? x.e[i] : y.e[i];
        exp_sum[i] -= (tool->party == nsc::ALICE) ? 127 : 0;
        exp_sum[i] &= e_mask;
    }
    reveal(tool, nsc::ALICE, x);
    if (!do_square) reveal(tool, nsc::ALICE, y);
    reveal(tool, nsc::ALICE, exp_sum.data(), 9, 0);

    // Compute the product of mantissas. If the vector size is at least 3, we split the
    // multiplication into 3 blocks of roughly equal size, and the compute the result of each
    // block in parallel.
    int m_ext_bits = m_bits + m_bits; // 48
    std::vector<uint64_t> ret_m = mantissa_mul_blocks<3,uint64_t,uint32_t,uint32_t,do_square>(
        tool, x.m, y.m, sz, m_ext_bits, m_bits, true, m_bits, true);

    // // Test of multiplication without carry terms
    // int m_ext_bits = m_bits + m_bits; // 48
    // std::vector<uint64_t> ret_m;
    // if (do_square) {
    //     setup_rOT_square(tool, 0, sz, m_bits, m_bits);
    //     ret_m = mantissa_square<uint64_t>(tool, 0, x.m, sz, m_bits);
    // } else {
    //     setup_rOT_mul(tool, 0, sz, m_bits, m_bits, m_bits);
    //     ret_m = mantissa_mul<uint64_t>(tool, 0, x.m, y.m, sz, m_bits);
    // }
    // reveal(tool, nsc::ALICE, ret_m.data(), m_bits, 0);
    // return x;

    // // Test of different bitwidth multiplication
    // int m_ext_bits = m_bits + m_bits; // 48
    // std::vector<uint64_t> ret_m;
    // int x_bits = 13, y_bits = 8;
    // reveal(tool, nsc::ALICE, x.m, x_bits, 0);
    // if (do_square) {
    //     setup_rOT_square(tool, 0, sz, m_ext_bits, x_bits);
    //     ret_m = mantissa_square<uint64_t>(tool, 0, x.m, sz, m_ext_bits,
    //         x_bits, true);
    // } else {
    //     reveal(tool, nsc::ALICE, y.m, y_bits, 0);
    //     setup_rOT_mul(tool, 0, sz, m_ext_bits, x_bits, y_bits);
    //     ret_m = mantissa_mul<uint64_t>(tool, 0, x.m, y.m, sz, m_ext_bits,
    //         x_bits, true, y_bits, true);
    // }
    // reveal(tool, nsc::ALICE, ret_m.data(), m_ext_bits, 0);
    // return x;

    // Truncate the first 22 mantissa bits.
    std::vector<uint8_t> block_bits = {8, 7, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, m_ext_bits, block_bits, ret_m.data());

    // Shift mantissa in-place so that the leftmost bit is 1, returing the shift amount.
    const F32Array *y_ptr = do_square ? &x : &y;
    F32Array ret = shift_mantissa_inplace(tool, &x, y_ptr, ret_m, exp_sum, 2);
    return std::move(ret);
}
// To avoid linkage failure
template F32Array mul<false>(NSCtool *tool, const F32Array &x, const F32Array &y);
template F32Array mul<true>(NSCtool *tool, const F32Array &x, const F32Array &y);


F32Array div(NSCtool *tool, const F32Array &x, const F32Array &y) {
    // TODO: Notation of integral and fractional bits is reverses in some parts. Fix that.
    // TODO: split and parallelize multiplications when possible in div, sqrt and log
    assert(x.size == y.size);
    int sz = x.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent
    bool less_comm = true; // use extra rounds to reduce comm. bits

    // Compute the difference of exponents (recall that exponents are shifted by 127).
    uint64_t exp_bias = (tool->party == nsc::ALICE) ? 127 : 0;
    std::vector<uint16_t> exp_diff(sz);
    for (int i = 0; i < sz; i++) {
        exp_diff[i] = x.e[i] - y.e[i] + exp_bias;
    }
    reveal(tool, nsc::ALICE, x);
    reveal(tool, nsc::ALICE, y);
    reveal(tool, nsc::ALICE, exp_diff.data(), 9, 0);

    // Split y's mantissa into the leftmost 8 bits after the leading 1 (head), and the
    // rightmost 15 bits (tail). The tail is not need though.
    constexpr uint8_t head_bits = 8;
    std::vector<uint8_t> y_m_head(sz);
    std::vector<uint8_t> block_bits = {8, 7};
    truncate_bits_inplace(tool, y.m, sz, m_bits-1, block_bits, y_m_head.data());

    // We compute 9-bits b10 and from a LUT using y_m_head. b10 satisfies
    // 1 <= ((b10+1)*2^-9) * (y_m_head*2^-8) < 1 + 2^-8. Define
    // g10 = ((b10+1)*2^-9) * y.m, then 1 <= g10 < 1 + 2^-7.
    // The 9th bit of b10 is always 1 and (b10+1)*2^-9 <= 1.
    tool->setup_rOT_threads(sz, 8);
    std::vector<uint64_t> b10 = LUT_private_fun(tool, 0, 0, tool->tables.approx_inv_table,
            y_m_head.data(), sz, 8, 9, 0, false, false);
    reveal(tool, nsc::ALICE, b10.data(), 9, 0);

    // The division x.m/y.m can be written as w/(1 + 2^-7*z) where w = ((b10+1)*2^-9)*x.m and
    // z = 2^7*(g10 - 1). We compute w with 2+(9+23) bits and z with 1+(9+23-7) bits. As
    // (b10+1)*2^-9 <= 1 then the 2nd integral bit of w is always 0. Also, as
    // 1 <= g10 < 1 + 2^-7 then 0 <= z < 1, so the 1st integral bit of z is always 0.
    // In a field of 26 bits with 25 fractional bits we have that z ~ g10*2^7, so no
    // subtraction is needed.
    // To compute these terms we need to extend x.m by 10 bits and y.m by 2 bits.
    std::vector<uint64_t> z, w, x_ext, y_ext;
    setup_rOT_mul(tool, 0, sz, 1+(9+23-7), 9, m_bits);
    tool->set_task(2, 0, [tool, sz, m_bits, &b10, &y, &z](int tt, int tid){
        z = mantissa_mul<uint64_t>(tool, tid, b10.data(), y.m, sz, 1+(9+23-7), 9, true, m_bits,
            true);});
    setup_rOT_mul(tool, 1, sz, 2+9+23, 9, m_bits);
    tool->set_task(2, 1, [tool, sz, m_bits, &b10, &x, &w](int tt, int tid){
        w = mantissa_mul<uint64_t>(tool, tid, b10.data(), x.m, sz, 2+9+23, 9, true, m_bits,
            true);});
    tool->setup_rOT_threads(sz, 0, 0, 1, 0, 0, 1);
    tool->set_task(2, 2, [tool, sz, m_bits, &x, &y, &x_ext, &y_ext](int tt, int tid){
        auto out = fast_carry_ext(tool, tt, tid, sz, x.m, m_bits, 10, true, y.m, m_bits, 2,
            true);
        x_ext = std::move(out[0]);
        y_ext = std::move(out[1]);
        });
    tool->run_tasks();
    // Add (2^-9)*factor to get the desired products. These additions will never overflow
    // because (b10+1) <= 1.
    for (int i = 0; i < sz; i++) {
        z[i] += y_ext[i];
        w[i] += x_ext[i];
    }
    reveal(tool, nsc::ALICE, z.data(), 1+(9+23-7), 0);
    reveal(tool, nsc::ALICE, w.data(), 2+9+23, 0);

    // From the binomial theorem we have that
    // w/(1 + 2^-7*z) = w*(1 - 2^-7*z)*(1 + 2-^-14*z^2)/(1 - 2^-28*z^4)
    // w/(1 + 2^-7*z) ~>= w*(1 - 2^-7*z)*(1 + 2-^-14*z^2)
    // w/(1 + 2^-7*z) ~>= w*(1 - 2^-7*z + 2-^-14*z^2 - 2^-21*z^3)
    // w/(1 + 2^-7*z) ~>= w*(1 - 2^-7*f), where f = z - 2-^-7*z^2 + 2^-14*z^3. To compute f,
    // first we truncate z to 1+21 bits. In parallel we truncate w to 2+28 bits.
    tool->setup_rOT_threads(sz, 4, 0, 0, 4);
    tool->set_task(0, 0, [tool, sz, &z](int tt, int tid){
        truncate_bits_noblock(tool, tt, tid, z.data(), sz, 1+(9+23-7), 4, z.data());});
    tool->set_task(1, 0, [tool, sz, &w](int tt, int tid){
        truncate_bits_noblock(tool, tt, tid, w.data(), sz, 2+9+23, 4, w.data());});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, z.data(), 1+21, 0);
    reveal(tool, nsc::ALICE, w.data(), 2+28, 0);

    // Compute z^2 in a field of 1+(2*21) bits. As 0 <= z < 1 then 0 <= z^1 < 1 as well, so the
    // first integral bit of z^2 is always 0.
    // setup_rOT_square(tool, 0, sz, 1+(2*21), 1+21);
    // std::vector<uint64_t> z_sq = mantissa_square<uint64_t>(tool, 0, z.data(), sz, 1+(2*21),
    //     1+21, false);
    // reveal(tool, nsc::ALICE, z_sq.data(), 1+(2*21), 0);
    std::vector<uint64_t> z_sq = mantissa_square_blocks<3,uint64_t>(tool, z.data(),
        sz, 1+(2*21), 1+21, false);

    // Truncate z^2 to 1+14 bits.
    // TODO: should I use cheaper truncation here?
    block_bits = {7, 7, 7, 7};
    truncate_bits_inplace(tool, z_sq.data(), sz, 1+(2*21), block_bits, z_sq.data(), less_comm);

    // Compute z^3 in a field of 1+(14+21) bits. As 0 <= z < 1 then 0 <= z^3 < 1 as well, so the
    // first integral bit of z^3 is always 0.
    // setup_rOT_mul(tool, 0, sz, 1+(14+21), 1+14, 1+21);
    // std::vector<uint64_t> z_cb = mantissa_mul<uint64_t>(tool, 0, z_sq.data(), z.data(), sz,
    //     1+(14+21), 1+14, false, 1+21, false);
    // reveal(tool, nsc::ALICE, z_cb.data(), 1+(14+21), 0);
    std::vector<uint64_t> z_cb = mantissa_mul_blocks<3,uint64_t>(tool, z_sq.data(),
        z.data(), sz, 1+(14+21), 1+14, false, 1+21, false);

    // Truncate z^3 to 1+7 bits. In parallel we extend z^2 to 8+14 bits.
    // TODO: should I use cheaper truncation here?
    std::vector<std::vector<uint64_t>> ext_out;
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 1);
    tool->set_task(1, 2, [tool, sz, m_bits, &z_sq, &ext_out](int tt, int tid){
        ext_out = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz, z_sq.data(), 1+14, 7,
            false);});
    block_bits = {7, 7, 7, 7};
    truncate_bits_inplace(tool, z_cb.data(), sz, 1+(14+21), block_bits, z_cb.data());
    z_sq = std::move(ext_out[0]);
    reveal(tool, nsc::ALICE, z_sq.data(), 8+14, 0);

    // Extend z^3 to 15+7 bits.
    tool->setup_rOT_threads(sz, 1);
    z_cb = fast_carry_ext<uint64_t,uint64_t>(tool, 0, 0, sz, z_cb.data(), 1+7, 14, false)[0];
    reveal(tool, nsc::ALICE, z_cb.data(), 15+7, 0);

    // Compute f ~<= z - 2-^-7*z^2 + 2^-14*z^3 + 2*2^-21 in a field of 1+21 bits. Notice that
    // f >= z - 2-^-7*z^2 = z*(1 - 2-^-7*z) >= z*(1 - 2^-7) >= 0. Similarly
    // f = z*(1 - 2^-7*z + 2^-14*z^2) = z*(1 - 2^-7*z*(1 - 2^-7*z)). As f is increasing in z:
    // f <= 1 - 2^-7(1 - 2^-7) = 1 - 2^-17 + 2^-14. This means that
    // f + 4*2^-21 = 1 - 2^-17 + 2^-14 + 2^-19 < 1. Thus in a field of 1+21 bits the first
    // integral bit of the computed approximation of f is always 0.
    // Notice that the truncation error of z is no more than 2^-21*(1 - 2^-4) and the truncation
    // error of z^3 is no more than approximately 2^-21*(1 + 3*2^-7). Thus the combined error
    // of both terms is no more than 2^-21*(2 - 2^-4 + 3*2^-7) < 2*2^-21, so 2 units of bias
    // are enough to get an overestimator of f.
    uint32_t f_bias = (tool->party == nsc::ALICE) ? 2 : 0;
    std::vector<uint32_t> f(sz);
    for (int i = 0; i < sz; i++) f[i] = uint32_t(z[i]) - uint32_t(z_sq[i]) +
        uint32_t(z_cb[i]) + f_bias;
    reveal(tool, nsc::ALICE, f.data(), 1+21, 0);

    // Compute -w*f in a field of 2+(21+28) bits and store the result in ret_m. As 0 <= f< 1,
    // then 0 <= w*f <= w, and thus the second integral bit of w*f is always 0. As a consequence
    // the MSB of the stored -w*f is always 1.
    // setup_rOT_mul(tool, 0, sz, 2+(21+28), 1+21, 2+28);
    // std::vector<uint64_t> ret_m = mantissa_mul<uint64_t>(tool, 0, f.data(), w.data(),
    //     sz, 2+(21+28), 1+21, false, 2+28, false);
    std::vector<uint64_t> ret_m = mantissa_mul_blocks<3,uint64_t>(tool, f.data(),
        w.data(), sz, 2+(21+28), 1+21, false, 2+28, false);
    reveal(tool, nsc::ALICE, ret_m.data(), 2+(21+28), 0);

    // Truncate -w*f to 2+21 bits.
    // TODO: should I use cheaper truncation here?
    block_bits = {7, 7, 7, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, 2+(21+28), block_bits, ret_m.data(),
        less_comm);

    // Extend -w*f to 8+21 bits.
    tool->setup_rOT_threads(sz, 1);
    ret_m = fast_carry_ext<uint64_t,uint64_t>(tool, 0, 0, sz, ret_m.data(), 2+21, 6, false)[0];
    reveal(tool, nsc::ALICE, ret_m.data(), 8+21, 0);

    // Compute w* - w*f*2^-7 in a field of 1+28 bits and store the result in ret_m. The
    // computed result needs to be an underestimator of x.m/y.m, so we need an overestimator
    // of w*f. The previous truncation gives an underestimator of w*f, so we need to add one
    // ulp to get an overestimator of w*f.
    uint64_t one_ulp = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int i = 0; i < sz; i++) ret_m[i] = w[i] - (ret_m[i] + one_ulp);
    reveal(tool, nsc::ALICE, ret_m.data(), 1+28, 0);

    // Truncate ret_m to 1+25 bits.
    tool->setup_rOT_threads(sz, 3);
    truncate_bits_noblock(tool, 0, 0, ret_m.data(), sz, 1+28, 3, ret_m.data());
    reveal(tool, nsc::ALICE, ret_m.data(), 1+25, 0);

    // The error of 'ret_m' after truncating to 25 fractional bits is less than 2*2^-25, so the
    // correct rounded-down floating point value of x.m/y.m with 25 fractional bits, denoted as
    // v, is either ret_m or ret_m + 2^-25. It can be shown that 0.5 <= v <= 2 - 2^-25, so
    // ret_m + 2^-25 <= 2. This means that we need only 26 bits of storage for ret_m (1 for the
    // integral part and 25 for the fractional part). Notice that 0 <= x.m/y.m - v < 2^-25, so
    // 0 <= x.m - v*y.m < (2^-25)*y.m < 2^-24. If ret_m + 2^-25 is not v then ret_m = v and
    // -2^-24 < -(2^-25)*y.m <= x.m - (ret_m + 2^-25)*y.m < 0.. If ret_m + 2^-25 is equal to v
    // then we have that 0 <= x.m - (ret_m + 2^-25)*y.m < 2^-24. In short, the sign of the term
    // g = x.m - (ret_m + 2^-25)*y.m determines whether ret_m = v (g < 0) or ret_m + 2^-25 = v
    // (g >= 0). Moreover, we have that -2^-24 < g < 2^-24. Thus we can determine the sign of g
    // using its 24th rightmost fractional bit. That is, g < 0 iff the 24th rightmost fractional
    // bit is 1. Thus we can perform the multiplication and subtraction in a smaller field.
    // More precisely, after truncating ret_m down to 26 bits, the product (ret_m + 2^-25)*y.m
    // will have 25+23 fractional bits. So we only need a field of 25 bits to compute the 24th
    // rightmost fractional bit of g. Notice that x.m only has 23 fractional bits, so it does
    // not affect the 24th fractional bit of g. Thus, we can compute g ~= - (ret_m + 2^-25)*y.m
    // in the reduced multiplication field.
    // We need to truncate 21 bits of ret_m (we need a 26-bit mantissa for later) and extend
    // y.m by 1 bit. We do this in parallel.
    // setup_rOT_mul(tool, 0, sz, m_bits+1);
    // std::vector<uint64_t> g = mantissa_mul<uint64_t>(tool, 0, ret_m.data(), y_ext.data(),
    //     sz, m_bits+1);
    std::vector<uint64_t> g = mantissa_mul_blocks<3,uint64_t>(tool, ret_m.data(),
        y_ext.data(), sz, m_bits+1);
    // Add (2^-25)*y.m to get the desired product (these additions will never overflow). Then
    // we multiply by -1 to get g. We do not need to add x.m*2^25 because g is in a field of
    // 25 bits.
    for (int i = 0; i < sz; i++) {
        g[i] = -(g[i] + y_ext[i]);
        // g[i] += (uint64_t(x.m[i]) << 25); // does not change g
    }
    reveal(tool, nsc::ALICE, g.data(), m_bits+1, 0);

    // Truncate 24 bits of g
    block_bits = {6, 6, 6, 6};
    truncate_bits_inplace(tool, g.data(), sz, m_bits+1, block_bits, g.data());
    // Choose v from ret_m and ret_m + 2^-25.
    std::vector<std::vector<uint64_t>> ret_m_choices(2);
    ret_m_choices[0] = std::vector<uint64_t>(sz);
    ret_m_choices[1] = std::move(ret_m);
    for (int i = 0; i < sz; i++) {
        ret_m_choices[0][i] = ret_m_choices[1][i] + one_ulp;
    }
    // Reuse 'ret_m_firstbits' as a choice var.
    std::vector<uint8_t> choice_vector(sz);
    // for (int i = 0; i < sz; i++) choice_vector[i] = g[i] & 1;
    for (int i = 0; i < sz; i++) choice_vector[i] = g[i];
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    ret_m = bit_filter(tool, 0, ret_m_choices, choice_vector.data(), sz, 1,
        // Recall that v < 2, so we only need 1 integral bit + 25 fractional bits.
        26, false, 0);
    reveal(tool, nsc::ALICE, ret_m.data(), 26, 0);

    // Subtract 1 from the output exponent, so the mantissa is equivalenty multiplied by 2.
    // Notice that 1 <= 2v <= 4 - 2^-24, so now the MSBET1 of the mantissa is in one of the
    // two integral bits.
    if (tool->party == nsc::ALICE) for (int i = 0; i < sz; i++) exp_diff[i] -= 1;

    // Shift mantissa in-place so that the leftmost bit is 1, returning the shift amount. Notice
    // that at this point the mantissa has 26 bits and 2 integral bits, so this is exactly the
    // same case as in multiplication. Right now 'ret_m' is the correct 24-fractional-bit
    // truncation of x.m/y.m, so by rounding 'ret_m' we get the correct 23-fractional-bit
    // rounding of x.m/y.m. The function 'shift_mantissa_inplace' also performs this rounding.
    return std::move(shift_mantissa_inplace(tool, &x, &y, ret_m, exp_diff, 3));
}


#define NSC_SQRT_2 0x2D413CCCULL // 30-bit (29 fractional bits) rounded down sqrt(2), as ULL
F32Array sqrt(NSCtool *tool, const F32Array &x) {
    // TODO: Notation of integral and fractional bits is reverse here. Fix that.
    int sz = x.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent
    bool less_comm = true; // use extra rounds to reduce comm. bits

    // Divide exponent by 2. We set up a parallel task for this, which will be executed later.
    uint16_t bit8_mask = (1 << 8) - 1;
    uint16_t e_shift = (tool->party == nsc::ALICE) ? 127 : 0;
    std::vector<uint16_t> ret_exp(sz);
    std::vector<uint64_t> carry_bit;
    std::vector<uint8_t> choice_vec(sz);
    // for (int i = 0; i < sz; i++) choice_vec[i] = (x.e[i] - e_shift) & 1;
    for (int i = 0; i < sz; i++) choice_vec[i] = (x.e[i] + e_shift) & 1;
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 1);
    tool->set_task(1, 2, [tool, sz, &choice_vec, &carry_bit, &ret_exp, &x, e_shift, bit8_mask
    ](int tt, int tid){
        carry_bit = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[1-1],
            choice_vec.data(), sz, 1, 8, 0, false, true);
        for (int i = 0; i < sz; i++) {
            ret_exp[i] = x.e[i] + e_shift;
            ret_exp[i] = (ret_exp[i] >> 1) + carry_bit[i];
            // The first 8 bits are correct, but not the 9th bit, which must be zero.
            ret_exp[i] &= bit8_mask;
        }
    });
    reveal(tool, nsc::ALICE, x);

    // Split x's mantissa into the leftmost 8 bits after the leading 1 (head), and the
    // rightmost 15 bits (tail).
    uint64_t bit15_mask = (uint64_t(1) << 15) - 1;
    uint8_t head_bits = 8, tail_bits = 15;
    std::vector<uint64_t> x_m_head(sz), x_m_tail(sz);
    std::vector<uint8_t> x_m_head_firstbits(sz);
    std::vector<uint8_t> block_bits = {8, 7};
    std::vector<uint64_t> x_m_tail_carry = truncate_bits_inplace(tool, x.m, sz, m_bits,
        block_bits, x_m_head.data()); // this calls the previously set-up thread
    for (int i = 0; i < sz; i++) {
        x_m_tail[i] = x.m[i] & bit15_mask;
        x_m_head_firstbits[i] = x_m_head[i] & bit8_mask;
    }
    reveal(tool, nsc::ALICE, x_m_tail.data(), tail_bits, 0);
    reveal(tool, nsc::ALICE, ret_exp.data(), 8, 0);

    // We extend the tail of x.m to m_bits bits for free.
    for (int i = 0; i < sz; i++)
        x_m_tail[i] = (x_m_tail[i] - (x_m_tail_carry[i] << tail_bits)) & m_mask;
    reveal(tool, nsc::ALICE, x_m_tail.data(), m_bits, 0);

    // Compute a 28-fractional-bit quadratic Taylor approximation of (xmi_head^(3/2))*sqrt(x.m)
    // centered at the head of x.m. The approximation f is computed as f = (8*f0 + 4*f1 - f2)/8,
    // where f0 = x_m_head^2, f1 = x_m_head*x_m_tail, and f2 = x_m_tail^2.
    // We compute the products of each term in parallel. To do this, recall that the leftmost
    // bits of x_m_head and x_m_tail are 1 and 0, respectively.
    //
    // x_m_head has 1 integral bit, and we use one extra bit in the computation of x_m_head^2,
    // so f0 has 3 integral bits, and the leftmost one is 0.
    // The leftmost bit of x_m_tail is 0, so the leftmost bit of f1 is 0.
    // Similarly, the two leftmost bits of f2 are 0, so we can use one less bit to compute f2.
    //
    // Notice that we don't need to store extra bits to compute 8*f0 and 4*f1 later, as the
    // factors are powers of two.
    std::vector<uint64_t> f0, f1, f2;
    setup_rOT_square(tool, 0, sz, 2*head_bits+3, head_bits+1);
    tool->set_task(2, 0, [tool, sz, head_bits, &x_m_head, &f0](int tt, int tid){
        f0 = mantissa_square<uint64_t>(tool, tid, x_m_head.data(), sz, 2*head_bits+3,
            head_bits+1, true);});
    setup_rOT_mul(tool, 1, sz, head_bits+tail_bits+2, head_bits+1, tail_bits+1);
    tool->set_task(2, 1, [tool, sz, head_bits, tail_bits, &x_m_head, &x_m_tail, &f1
    ](int tt, int tid){
        f1 = mantissa_mul<uint64_t>(tool, tid, x_m_head.data(), x_m_tail.data(), sz,
            head_bits+tail_bits+2, head_bits+1, true, tail_bits+1, false);});
    setup_rOT_square(tool, 2, sz, 2*tail_bits+1, tail_bits+1);
    tool->set_task(2, 2, [tool, sz, tail_bits, &x_m_tail, &f2](int tt, int tid){
        f2 = mantissa_square<uint64_t>(tool, tid, x_m_tail.data(), sz, 2*tail_bits+1,
            tail_bits+1, false);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, f0.data(), 2*head_bits+3, 0);
    reveal(tool, nsc::ALICE, f1.data(), head_bits+tail_bits+2, 0);
    reveal(tool, nsc::ALICE, f2.data(), 2*tail_bits+1, 0);

    // Compute 8*f0 and 4*f1, storing the results in-place. This adds 3 integral bits to f0
    // and 2 integral bits to f1.
    for (int i = 0; i < sz; i++) {
        f0[i] <<= 3;
        f1[i] <<= 2;
    }
    reveal(tool, nsc::ALICE, f0.data(), 2*head_bits+6, 0);
    reveal(tool, nsc::ALICE, f1.data(), head_bits+tail_bits+4, 0);

    // Extend 8*f0, 4*f1 and f2 so that they all have 6 integral bits. To do this we:
    // Add '1+2*head_bits+1+3' zero bits to the left of f2.
    // Add 'head_bits+1+1' zero bits to the left of f1, and add
    // '(tail_bits-head_bits) + head_bits' zero bits to the right of f1.
    // Add '(2*tail_bits-2*head_bits) + 2*head_bits' zero bits to the right of f0.
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    tool->set_task(2, 0, [tool, sz, head_bits, tail_bits, &f2, &f1](int tt, int tid){
        auto output = fast_carry_ext(tool, tt, tid, sz, f2.data(), 2*tail_bits+1,
            2*head_bits+5, false, f1.data(), head_bits+tail_bits+4, head_bits+2, false);
        f2 = output[0];
        f1 = output[1];});
    // We also compute, in parallel, a lower approximation of xmi_head^(-3/2) - 2^-28 using the
    // head of x.m. As the last bit of the head is 1, we don't need to send it.
    // We also extend the output exponent by 1 bit. To do this we compute the carry bit of the
    // exponent. We set up the task in a parallel thread.
    std::vector<uint64_t> xmi_approx;
    for (int i = 0; i < sz; i++) choice_vec[i] = ret_exp[i] & bit8_mask;
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 8, 8);
    tool->set_task(1, 1, [tool, sz, &x_m_head_firstbits, &xmi_approx](int tt, int tid){
        xmi_approx = LUT_private_fun(tool, tt, tid, tool->tables.invp_3d2_table,
            x_m_head_firstbits.data(), sz, 8, 29, 0);});
    tool->set_task(1, 2, [tool, sz, &choice_vec, &carry_bit](int tt, int tid){
        carry_bit = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[8-1],
            choice_vec.data(), sz, 8, 1, 0, false, true);});
    tool->run_tasks();
    for (int i = 0; i < sz; i++) {
        f1[i] <<= tail_bits;
        f0[i] <<= 2*tail_bits;
    }
    reveal(tool, nsc::ALICE, f0.data(), 2*m_bits+4, 0);
    reveal(tool, nsc::ALICE, f1.data(), 2*m_bits+4, 0);
    reveal(tool, nsc::ALICE, f2.data(), 2*m_bits+4, 0);
    reveal(tool, nsc::ALICE, xmi_approx.data(), 29, 0);

    // Extended the output exponent by 1 bit.
    for (int i = 0; i < sz; i++) ret_exp[i] -= carry_bit[i] << 8;
    reveal(tool, nsc::ALICE, ret_exp.data(), 9, 0);

    // Compute 8*f = 8*f0 + 4*f1 - f2. Notice that
    // f <= f0 + f1 = x_m_head^2 + x_m_head*x_tail = x_m_head * x.m <= x.m^2 < 4. Thus, if f is
    // computed with 3 integral bits, the leftmost one will be zero. Similarly, 8*f < 2^5.
    // Recall that 8*f0, 4*f1 and f2 all have 6 integral bits, so 8*f is computed
    // with 6 integral bits, and the leftmost one is zero.
    // f can be computed later as (8*f)/8, which can be done by truncating 3 additional bits.
    std::vector<uint64_t> ret_m(sz);
    for (int i = 0; i < sz; i++) ret_m[i] = f0[i] + f1[i] - f2[i]; // = 8*f
    reveal(tool, nsc::ALICE, ret_m.data(), 2*m_bits+4, 0);

    // Recall that c_e has 30 bits and one integral bit. As xmi_approx has one integral bit and
    // xmi_approx + 2^-28 <= 1, then w = c_e*(xmi_approx + 2^-28) has two integral bits, and the
    // leftmost one is 0. First we need to extend xmi_approx to 29+30=59 bits.
    tool->setup_rOT_threads(sz, 1);
    tool->set_task(0, 0, [tool, sz, &xmi_approx, &x](int tt, int tid){
        xmi_approx = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz, xmi_approx.data(),
            29, 30, false)[0];});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, xmi_approx.data(), 59, 0);

    // If the first bit of x.e is 0 then the exponent is odd, and we must multiply the mantissa
    // by sqrt(2) to compensate. Else, we leave the mantissa unchanged. In other words, we must
    // multiply the mantissa by a number c_e, where c_e = sqrt(2) if the first bit of x.e is 0,
    // and c_e = 1 otherwise. We represent c_e as a 30-bit number with one integral bit. The
    // compensation will be performed later, for now we only compute the choice vector,
    // corresponding to the first bit of x.e.
    for (int i = 0; i < sz; i++) choice_vec[i] = x.e[i] & 1;

    // Compute the possible values of w = c_e*(xmi_approx + 2^-28), depending on c_e.
    std::vector<std::vector<uint64_t>> choices = {std::vector<uint64_t>(sz),
        std::vector<uint64_t>(sz)};
    for (int i = 0; i < sz; i++) {
        choices[1][i] = xmi_approx[i];
        choices[1][i] += (tool->party == nsc::ALICE) ? 1 : 0;
        choices[0][i] = choices[1][i] * NSC_SQRT_2;
        choices[1][i] <<= 29;
    }

    // Truncate ret_m from its 46+6 bits down to 27+(6-3) bits. w needs to be truncated too
    // (from 57+2 bits to 28+2 bits), but we only do the first step of ret_m's truncation here.
    // First we split the last bits of ret_m into blocks and compute the possible carries.
    // In parallel we choose the right value of w. Recall that (xmi_approx + 2^-28) <= 1, so
    // w <= sqrt(2). Moreover, w has 2 integral bits, so the leftmost one is zero. To do this,
    // note that choice_vec is storing the first bit of x's exponent right now.
    std::vector<uint64_t> w;
    tool->setup_rOT_threads(sz, 0, 0, 1, 0, 0, 1);
    tool->set_task(2, 2, [tool, sz, &choices, &choice_vec, &w](int tt, int tid){
        w = bit_filter(tool, tid, choices, choice_vec.data(), sz, 1, 59, false, 0);});
    block_bits = {8, 7, 7};
    auto ret_m_blocks_data = truncate_bits_blocks(tool, ret_m.data(), sz,
        2*m_bits+4, block_bits);
    reveal(tool, nsc::ALICE, w.data(), 59, 0);

    // Perform ret_m's truncation in a parallel thread
    // TODO: At some point it would be nice the parallelize the two truncations in full, thus
    // saving one round. This also apply to aother operations that could be parallelized if
    // more threads were available.
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 2*3-1);
    tool->set_task(1, 2, [tool, sz, m_bits, &ret_m, &ret_m_blocks_data](int tt, int tid){
        truncate_bits_final(tool, tt, tid, ret_m.data(), sz, 2*m_bits+4, 3, 22,
            ret_m_blocks_data.first, ret_m.data());});
    // Truncate w; this invokes the thread truncating ret_m.
    block_bits = {8, 7, 7, 7};
    truncate_bits_inplace(tool, w.data(), sz, 59, block_bits, w.data(), less_comm);
    reveal(tool, nsc::ALICE, ret_m.data(), 30, 0);

    // We compute w*f, and store it in ret_m. This yields an underestimator of
    // z = c_e*sqrt(x.m) with error less than 2^-24. Notice that z = c_e*sqrt(2 - (2 - x.m)),
    // so z <= c_e*(sqrt(2) - (2 - x.m)/2) <= sqrt(2)*(sqrt(2) - (2 - x.m)/2)
    // z <= 2 - sqrt(1/2)(2 - x.m) <= 2 - sqrt(1/2)(2^-23) < 2 - 2^-24. As w*f <= z, then we
    // can compute the product with only 1 integral bit. However, we will compute the product
    // with 3 integral bits, as this will prove convenient later.
    // setup_rOT_mul(tool, 0, sz, 58, 30, 30);
    // ret_m = mantissa_mul<uint64_t>(tool, 0, w.data(), ret_m.data(), sz, 58, 30, false, 30,
    //     false);
    // reveal(tool, nsc::ALICE, ret_m.data(), 58, 0);
    ret_m = mantissa_mul_blocks<3,uint64_t>(tool, w.data(), ret_m.data(), sz, 58, 30, false,
        30, false);

    // Truncate ret_m from 55+3 bits to 24+3 bits. Notice that ret_m <= z < 2 - 2^-24, so
    // ret_m + 2^-24 < 2.
    // In parallel we compute the 22nd and 23rd fractional bits of c_e^2 * x.m; this will be
    // useful later.
    uint64_t bit2_mask = (uint64_t(1) << 2) - 1;
    for (int i = 0; i < sz; i++) { // re-use 'choices' to compute c_e^2 * x.m
        choices[1][i] = x.m[i] & bit2_mask;        // case c_e^2 = 1
        choices[0][i] = (x.m[i] << 1) & bit2_mask; // case c_e^2 = 2 TODO: is this correct?
    }
    // Set up parallel thread to choose the correct value of (the last bits of) c_e^2 * x.m.
    // Recall that choice_vec is storing the first bit of x's exponent right now.
    std::vector<uint64_t> c_e_sq_x_m;
    tool->setup_rOT_threads(sz, 0, 0, 1, 0, 0, 1);
    tool->set_task(2, 2, [tool, sz, &choices, &choice_vec, &c_e_sq_x_m](int tt, int tid){
        c_e_sq_x_m = bit_filter(tool, tid, choices, choice_vec.data(),
            sz, 1, 2, false, 0);});
    //Truncate ret_m; this invokes the thread computing c_e^2 * x.m.
    block_bits = {8, 8, 8, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, 58, block_bits, ret_m.data(), less_comm);
    reveal(tool, nsc::ALICE, c_e_sq_x_m.data(), 2, 0);

    // The error of 'ret_m' after truncating to 24 fractional bits is less than 2*2^-24, so the
    // correct rounded-down floating point value of z = c_e*sqrt(x.m) with 24 fractional bits,
    // denoted as v, is either ret_m or ret_m + 2^-24. Notice that 0 <= z - v < 2^-24,
    // v <= z < 2 and z^2 - v^2 = (z - v)(z + v), so 0 <= z^2 - v^2 < (2^-24)*(z + v) < 4*2^-24.
    // As z^2 = c_e^2 * x.m, then
    // 0 <= c_e^2 * x.m - v^2 < 4*2^-24.
    // 0 <= c_e^2 * x.m - (ret_m + 2^-24)^2 < 2^-22.
    //
    // If ret_m + 2^-24 is equal to v then we have that
    // 0 <= c_e^2 * x.m - (ret_m + 2^-25)^2 < 4*2^-24.
    //
    // If ret_m is equal to v then
    // v <= z < ret_m + 2^-24, so v^2 <= z^2 < (ret_m + 2^-24)^2 and
    // v^2 - (ret_m + 2^-24)^2 <= z^2 - (ret_m + 2^-24)^2 < 0
    // v^2 - (v + 2^-24)^2 <= z^2 - (ret_m + 2^-24)^2 < 0
    // -2v*(2^-24) - 2^-48 <= z^2 - (ret_m + 2^-24)^2 < 0. Recall that v <= 2 - 2^-23, so
    // -2(2 - 2^-23)*(2^-24) - 2^-48 <= z^2 - (ret_m + 2^-24)^2 < 0.
    // -4*2^-24 + 3*2^-48 <= z^2 - (ret_m + 2^-24)^2 < 0.
    // -4*2^-22 < c_e^2 * x.m - (ret_m + 2^-24)^2 < 0.
    //
    // In short, the sign of the term g = c_e^2 * x.m - (ret_m + 2^-24)^2 determines whether
    // ret_m = v (g < 0) or ret_m + 2^-24 = v (g >= 0). Moreover, we have that
    // -2^-22 < g < 2^-22. Thus we can determine the sign of g
    // using its 22nd rightmost fractional bit. That is, g < 0 iff the 22nd rightmost fractional
    // bit is 1. Thus we can perform the multiplication and subtraction in a smaller field.
    // More precisely, after truncating ret_m down to 24+3 bits, the product (ret_m + 2^-24)^2
    // will have 48+6 bits (with no overflow, as ret_m + 2^-24 < z + 2^-24 < 2). So we only need
    // a field of 27 bits to compute the 22nd rightmost fractional bit of g.

    // ret_m already has 27 bits, so we compute (ret_m + 2^-24)^2 directly, and store it in g.
    std::vector<uint64_t> g(sz);
    for (int i = 0; i < sz; i++) {
        g[i] = ret_m[i];
        g[i] += (tool->party == nsc::ALICE) ? 1 : 0;
    }
    // setup_rOT_square(tool, 0, sz, 27);
    // g = mantissa_square<uint64_t>(tool, 0, g.data(), sz, 27);
    // reveal(tool, nsc::ALICE, g.data(), 27, 0);
    g = mantissa_square_blocks<3,uint64_t>(tool, g.data(), sz, 27);

    // Add 25 bits to the right of c_e_sq_x_m, for a total of 27 bits
    for (int i = 0; i < sz; i++) c_e_sq_x_m[i] <<= 25;

    // Compute g = c_e^2 * x.m - (ret_m + 2^-24)^2
    for (int i = 0; i < sz; i++) g[i] = c_e_sq_x_m[i] - g[i];
    reveal(tool, nsc::ALICE, g.data(), 27, 0);

    // Truncate 26 bits of g to get the leftmost one. This bit is 0 iff g >= 0.
    // In a parallel thread we compute the NaN flag of the output.
    for (int i = 0; i < sz; i++) {
        // Concatenate x's flags to compute the output's NaN flag
        choice_vec[i] = ((x.zb[i] & 1) << 3) | ((x.ib[i] & 1) << 2) | ((x.nb[i] & 1) << 1) |
            (x.s[i] & 1); // Reuse 'choice_vec' as a choice var
    }
    std::vector<uint8_t> nan_flag;
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 4);
    tool->set_task(1, 2, [tool, sz, &choice_vec, &nan_flag](int tt, int tid){
        nan_flag = LUT_private_fun(tool, tt, tid, tool->tables.sqrt_nan_table,
            choice_vec.data(), sz, 4, 1, 1, true);});
    // Truncate g; this calls the thread computing the NaN flag of the output.
    block_bits = {7, 7, 6, 6};
    truncate_bits_inplace(tool, g.data(), sz, 27, block_bits, g.data());

    // Choose v from ret_m and ret_m + 2^-24 (re-use choices to avoid allocations).
    choices[0] = std::vector<uint64_t>(sz);
    choices[1] = std::move(ret_m);
    for (int i = 0; i < sz; i++) {
        choices[0][i] = choices[1][i];
        choices[0][i] += (tool->party == nsc::ALICE) ? 1 : 0;
    }
    // Reuse 'choice_vec' as a choice var.
    for (int i = 0; i < sz; i++) choice_vec[i] = g[i] & 1;
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    ret_m = bit_filter(tool, 0, choices, choice_vec.data(), sz, 1,
        // Recall that 1 <= v < 2, so we only need 1 integral bit + 24 fractional bits.
        25, false, 0);
    reveal(tool, nsc::ALICE, ret_m.data(), 25, 0);

    // We round the mantissa's last bit to get the correctly-rounded 23-fractional-bit
    // mantissa. Recall that v <= z < 2 - 2^-24, so v + 2^-24 < 2. Thus, rounding the last bit
    // causes no overflow.
    // TODO: round mantissa in parallel with the task choosing the correct mantissa, to save
    // one round.
    if (tool->party == nsc::ALICE) for (int i = 0; i < sz; i++) ret_m[i] += 1;
    for (int i = 0; i < sz; i++) choice_vec[i] = ret_m[i] & 1;
    // We reuse output vars to avoid allocations
    tool->setup_rOT_threads(sz, 1);
    carry_bit = LUT_private_fun(tool, 0, 0, tool->tables.carry_bit_tables[1-1],
        choice_vec.data(), sz, 1, m_bits, 0, false, true);
    for (int i = 0; i < sz; i++) ret_m[i] = (ret_m[i] >> 1) + carry_bit[i];
    reveal(tool, nsc::ALICE, ret_m.data(), m_bits, 0);

    // Create output variable and compute flags. Notice that the 'sqrt' function contracts the
    // input towards 1, so it never under/overflows. In particular, any finite non-zero positive
    // input has a finite, non-zero positive output.
    // TODO: does this way of computing the flags conform to the IEEE754 standard?
    F32Array ret(sz);
    for (int i = 0; i < sz; i++) {
        ret.s[i] = 0; // output of 'sqrt' is never negative
        ret.nb[i] = nan_flag[i] & 1;
        ret.ib[i] = x.ib[i];
        ret.zb[i] = x.zb[i];
        ret.m[i] = ret_m[i] & m_mask;
        ret.e[i] = ret_exp[i] & e_mask;
    }

    return ret;
}


F32Array square(NSCtool *tool, const F32Array &x) {
    return std::move(mul<true>(tool, x, x));
}


#define NSC_LOG_2 0x58B90BFULL // 28-bit (27 fractional bits) rounded down log(2), as ULL
#define NSC_INV_3 0x2AAULL // 12-bit (11 fractional bits) rounded down 1/3, as ULL
// TODO: make sure that the log function is monotone.
F32Array log(NSCtool *tool, const F32Array &x) {
    int sz = x.size;
    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 24 bits in mantissa
    uint16_t e_mask = (1 << e_bits) - 1; // 9 bits in expoenent
    bool less_comm = true; // use extra rounds to reduce comm. bits

    reveal(tool, nsc::ALICE, x);

    // Split x's mantissa into the leftmost 9 bits before the leading 1 (head).
    uint64_t bit8_mask = (1 << 8) - 1;
    uint8_t head_bits = 9;
    std::vector<uint64_t> x_m_head(sz);
    std::vector<uint8_t> x_m_head_firstbits(sz);
    std::vector<uint8_t> block_bits = {7, 7};
    truncate_bits_inplace(tool, x.m, sz, m_bits, block_bits, x_m_head.data());
    for (int i = 0; i < sz; i++) x_m_head_firstbits[i] = x_m_head[i] & bit8_mask;

    // If x.m >= 3/2 then we use x.m/2 instead for computing the logarithm, and then we add
    // 1 to the exponent. This lead to two procedures that must be computed (in parallel),
    // before choosing the correct one.
    //
    // For the case x.m < 3/2 we compute 10-bits b10 and 36-bits t10 from a LUT using x_m_head.
    // b10 satisfies
    // 1 <= ((b10+1)*2^-10) * (x_m_head*2^-9) < 1 + 2^-9. Define
    // g10 = ((b10+1)*2^-10) * x.m, then 1 <= g10 < 1 + 2^-8. We can also write
    // log(x.m) = -log((b10+1)*2^-10) + log(g10), and t10 satisfies
    // t10 ~<= -log((b10+1)*2^-10), so log(x.m) ~>= t10 + log(g10).
    // b10 and t10 are used only when x.m < 3/2, in which case the 9th bit of x_m_head
    // is 0, so we don't need to send it. Moreover, the 10th bit of b10 is always 1, and the
    // 36th bit of t10 is always 0.
    std::vector<uint64_t> b10, t10(sz), b11, t11(sz);
    tool->setup_rOT_threads(sz, 8);
    tool->set_task(0, 0, [tool, sz, &x_m_head_firstbits, &b10](int tt, int tid){
        b10 = LUT_private_fun(tool, tt, tid, tool->tables.log_b10_table,
            x_m_head_firstbits.data(), sz, 8, 10+36, 0, false, false, 10);});
    // For the case x.m >= 3/2 we compute 9-bits b11 and 36-bits t11 from a LUT using x_m_head.
    // b11 satisfies
    // 1 - 2^-9 <= (1+(b11*2^-9)) * (x_m_head*2^-10 + 2^-10 - 2^-24) < 1. Define
    // g11 = (1+(b11*2^-9)) * x.m/2, then 1 - 2^-8 <= g11 < 1. We can also write
    // log(x.m/2) = -log(1+(b11*2^-9)) + log(g11), and t11 satisfies
    // t11 ~<= log(1+(b11*2^-9)), so log(x.m/2) ~<= -t11 + log(g11).
    // b11 and t11 are used only when x.m >= 3/2, in which case the 9th bit of x_m_head
    // is 1, so we don't need to send it. Moreover, the 9th bit of b11 is always 0, and the
    // 36th bit of t11 is always 0.
    //
    // To compute whether x.m >= 3/2 or not, we simply check the 2nd leftmost bit of x.m. To
    // reveal this bit we first compute the carry of the other 8 bits. This carry is provided
    // by the LUT that provides b11 and t11
    tool->setup_rOT_threads(sz, 0, 0, 0, 8);
    tool->set_task(1, 0, [tool, sz, &x_m_head_firstbits, &b11](int tt, int tid){
        b11 = LUT_private_fun(tool, tt, tid, tool->tables.log_b11_table,
            x_m_head_firstbits.data(), sz, 8, 1+9+36, 1, false, true, 9);});
    tool->run_tasks();

    // Recover the 2nd leftmost bit of x.m, and the terms t10, t11 and b11
    std::vector<uint8_t> xm_geq_3d2(sz);
    for (int i = 0; i < sz; i++)
        xm_geq_3d2[i] = ((x_m_head[i] >> 8) + (b11[i] & 1)) & 1;
    for (int i = 0; i < sz; i++) t10[i] = (b10[i] >> 10);
    for (int i = 0; i < sz; i++) t11[i] = (b11[i] >> 10);
    for (int i = 0; i < sz; i++) b11[i] >>= 1;
    reveal(tool, nsc::ALICE, xm_geq_3d2.data(), 1, 0);
    reveal(tool, nsc::ALICE, b10.data(), 10, 0);
    reveal(tool, nsc::ALICE, t10.data(), 36, 0);
    reveal(tool, nsc::ALICE, b11.data(), 9, 0);
    reveal(tool, nsc::ALICE, t11.data(), 36, 0);

    // Compute g20 = (g10 - 1)*2^8. b10 has 10 fractional bits, so g10 has 10+23=33 fractional
    // bits. Thus, g20 has 33-8=25 fractional bits. As 1 <= g10 < 1 + 2^-8 then 0 <= g20 < 1.
    // In a field of 27 bits, if x.m < 3/2 then g20 will have 2 integral bits, and both of them
    // will be 0.
    // In parallel we compute g21 = (1 - g11)*2^8. b10 has 9 fractional bits, so g11 has
    // 9+24=33 fractional bits. Thus, g20 has 33-8=25 fractional bits. As 1 - 2^-8 <= g11 < 1
    // then 0 < g21 <= 1. In a field of 27 bits, if x.m >= 3/2 then g21 will have 2 integral
    // bits, and the leftmost one will be 0.
    // In a field of 27 bits with 25 fractional bits we have that g20 ~ g10*2^8, and
    // g21 ~ -g11*2^8.
    // To compute these terms we also need to extend x.m to 27 bits to the left.
    assert(m_bits == 24);
    std::vector<std::vector<uint64_t>> g2_choices(2);
    std::vector<uint64_t> x_m_ext;
    setup_rOT_mul(tool, 0, sz, 27, 10, 24);
    tool->set_task(2, 0, [tool, sz, &b10, &x, &g2_choices](int tt, int tid){
        g2_choices[0] = mantissa_mul<uint64_t>(tool, tid, b10.data(), x.m, sz, 27,
            10, true, 24, true);});
    setup_rOT_mul(tool, 1, sz, 27, 9, 24);
    tool->set_task(2, 1, [tool, sz, &b11, &x, &g2_choices](int tt, int tid){
        g2_choices[1] = mantissa_mul<uint64_t>(tool, tid, b11.data(), x.m, sz, 27,
            9, false, 24, true);});
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 1);
    tool->set_task(1, 2, [tool, sz, &x, &x_m_ext](int tt, int tid){
        x_m_ext = fast_carry_ext<uint32_t,uint32_t>(tool, tt, tid, sz, x.m, 24, 3, true)[0];});
    tool->run_tasks();
    for (int i = 0; i < sz; i++) g2_choices[0][i] += x_m_ext[i];
    for (int i = 0; i < sz; i++) g2_choices[1][i] = -(g2_choices[1][i] + (x_m_ext[i] << 9));
    reveal(tool, nsc::ALICE, x_m_ext.data(), 27, 0);
    reveal(tool, nsc::ALICE, g2_choices[0].data(), 27, 0);
    reveal(tool, nsc::ALICE, g2_choices[1].data(), 27, 0);

    // Compute w = |x.e - 127 + xm_geq_3d2|, and store the result in 'ret_m'. Notice that
    // x.e - 127 is the input exponent, so for a finite and non-zero x, the term
    // x.e - 127 + xm_geq_3d2 ranges from -126 to 127+1=128. This means that the 9th bit of
    // x.e - 127 + xm_geq_3d2 has the sign, as only 8 bits are needed to store the number.
    // First we choose between x.e - 127 and x.e - 126, depending on the value of xm_geq_3d2.
    // In parallel we choose g2=g20 if x.m < 3/2, and g2=g21 otherwise. Similarly, we choose
    // t1=t10 if x.m < 3/2, and t1=t11 otherwise.
    std::vector<uint64_t> ret_m;
    std::vector<std::vector<uint64_t>> choices = {std::vector<uint64_t>(sz),
        std::vector<uint64_t>(sz)};
    if (tool->party == nsc::ALICE) {
        for (int i = 0; i < sz; i++) {
            choices[0][i] = x.e[i] - 127;
            choices[1][i] = x.e[i] - 126;
        }
    } else {
        for (int i = 0; i < sz; i++) {
            choices[0][i] = x.e[i];
            choices[1][i] = x.e[i];
        }
    }
    std::vector<uint64_t> g2, t1;
    std::vector<std::vector<uint64_t>> t1_choices(2);
    t1_choices[0] = std::move(t10);
    t1_choices[1] = std::move(t11);
    tool->setup_rOT_threads(sz, 1, 1, 1, 1, 1, 1);
    tool->set_task(2, 0, [tool, sz, &choices, &xm_geq_3d2, &ret_m](int tt, int tid){
        ret_m = bit_filter(tool, tid, choices, xm_geq_3d2.data(), sz, 1, 9, false, 0);});
    tool->set_task(2, 1, [tool, sz, &g2_choices, &xm_geq_3d2, &g2](int tt, int tid){
        g2 = bit_filter(tool, tid, g2_choices, xm_geq_3d2.data(), sz, 1, 27, false, 0);});
    tool->set_task(2, 2, [tool, sz, &t1_choices, &xm_geq_3d2, &t1](int tt, int tid){
        t1 = bit_filter(tool, tid, t1_choices, xm_geq_3d2.data(), sz, 1, 36, false, 0);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, ret_m.data(), 9, 0);
    reveal(tool, nsc::ALICE, g2.data(), 27, 0);
    reveal(tool, nsc::ALICE, t1.data(), 36, 0);

    // Define g1=g10 if x.m < 3/2, and g1=g11 otherwise. Then |log(x.m)| ~>= t1 + |log(g1)|.
    // If x.m < 3/2 then |log(g1)| = log(1 + g20*2^-8) = log(1 + g2*2^-8). Otherwise
    // |log(g1)| = log(1 - g21*2^-8) = log(1 - g2*2^-8). For any z in [0,1] we can show that
    // |log(1 + z*2^-8)| >= 2^-8*|z|(1 - 2^-8*(z/2) + 2^-16*(z^2/3) - 2^-26). In this case the
    // absolute approximation error is no more than 2^-8*|z|*2^-26, and the relative error (to
    // the computed amount) is no more than 2^-26/(1 - 2^-9 + 2^-16/3 - 2^-26) < 1.002*2^-26.
    // Similarly, for any z in [-1,0] we can show that
    // |log(1 + z*2^-8)| >= 2^-8*|z|(1 - 2^-8*(z/2) + 2^-16*(z^2/3)). In this case the absolute
    // approximation error is no more than 2^-8*|z|*2^-26/(1 - 2^-8)^4. In turn, the relative
    // error is no more than 2^-26/(1 - 2^-8)^4 < 1.016*2^-26.

    // Extend g2 from 2+25 bits to (9+2)+25 bits. In parallel we choose between 1 and 1 - 2^-26
    // for the constant term of the log approximation, f0, using 2+26 bits.
    // In parallel we extract the 9th bit of ret_m, which is the sign of x.e + 127 + xm_geq_3d2,
    // and compute whether the first 8 bits of ret_m are zero or not. These bits are zero iff
    // x.e + 127 + xm_geq_3d2 = 0.
    // In parallel we also compute g3~g2, by truncating g2 to 2+12 bits.
    std::vector<uint64_t> f0, g2_ext;
    std::vector<uint8_t> exp_sign_and_zero, choice_vec(sz);
    for (int i = 0; i < sz; i++) choice_vec[i] = (ret_m[i] & bit8_mask);
    tool->setup_rOT_threads(sz, 0, 1, 0, 0, 1, 8);
    tool->set_task(0, 1, [tool, sz, &g2, &g2_ext](int tt, int tid){
        g2_ext = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz, g2.data(),
            2+25, 9, false)[0];});
    tool->set_task(1, 1, [tool, sz, &xm_geq_3d2, &f0](int tt, int tid){
        f0 = LUT_private_fun(tool, tt, tid, tool->tables.log_f0_table,
            xm_geq_3d2.data(), sz, 1, 2+26, 0, false, false);});
    tool->set_task(1, 2, [tool, sz, &choice_vec, &exp_sign_and_zero](int tt, int tid){
        // This table returns '(carry_bit << 1) | is_zero', we still need to get the sign from
        // the carry bit.
        exp_sign_and_zero = LUT_private_fun(tool, tt, tid,
            tool->tables.zero_and_carry_tables[8-1], choice_vec.data(),
            sz, 8, 2, 2, false, true);});
    std::vector<uint64_t> g3(sz);
    block_bits = {7, 6};
    truncate_bits_inplace(tool, g2.data(), sz, 2+25, block_bits, g3.data());
    g2 = std::move(g2_ext);
    for (int i = 0; i < sz; i++) {
        // Compute '(is_zero << 1) | sign' in 'exp_sign_and_zero'.
        exp_sign_and_zero[i] = ((exp_sign_and_zero[i] & 1) << 1) |
            (((exp_sign_and_zero[i] >> 1) + (ret_m[i] >> 8)) & 1);
    }
    reveal(tool, nsc::ALICE, g2.data(), (9+2)+25, 0);
    reveal(tool, nsc::ALICE, f0.data(), 2+26, 0);
    reveal(tool, nsc::ALICE, exp_sign_and_zero.data(), 2, 2);

    // Approximate g2^2 by computing g3^2 with 2+24 bits. As g2 \in [0,1] and
    // g3 <= g2 < g3 + 2^-12, then we can show that g3^2 <= g2^2 <= g3^2 + 2^-11 + 2^-22.
    // In parallel, compute the sign of the output using 'exp_sign_and_zero' and 'xm_geq_3d2'.
    // In parallel we also choose between g2 and -g2 for the linear term of the log
    // approximation, f1, using (9+2)+25 bits.
    // TODO: This truncated multiplication trick may be useful for division and square root.
    std::vector<uint64_t> f2;
    setup_rOT_square(tool, 0, sz, 2+24, 2+12);
    tool->set_task(2, 0, [tool, sz, &g3, &f2](int tt, int tid){
        f2 = mantissa_square<uint64_t>(tool, tid, g3.data(), sz, 2+24, 2+12, false);});
    std::vector<uint8_t> ret_s;
    uint8_t bit2_mask = (1 << 2) - 1;
    for (int i = 0; i < sz; i++) {
        choice_vec[i] = ((xm_geq_3d2[i] & 1) << 2) | (exp_sign_and_zero[i] & bit2_mask);
    }
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 3);
    tool->set_task(1, 1, [tool, sz, &choice_vec, &ret_s](int tt, int tid){
        ret_s = LUT_private_fun(tool, tt, tid, tool->tables.log_sign_table, choice_vec.data(),
            sz, 3, 1, 0, true, false);});
    // Reuse the 'choices' var
    choices[1] = std::move(g2);
    for (int i = 0; i < sz; i++) choices[0][i] = -choices[1][i];
    std::vector<uint64_t> f1;
    tool->setup_rOT_threads(sz, 0, 0, 1, 0, 0, 1);
    tool->set_task(2, 2, [tool, sz, &choices, &xm_geq_3d2, &f1](int tt, int tid){
        f1 = bit_filter(tool, tid, choices, xm_geq_3d2.data(), sz, 1, (9+2)+25, false, 0);});
    tool->run_tasks();
    g2 = std::move(choices[1]);
    reveal(tool, nsc::ALICE, g2.data(), (9+2)+25, 0);
    reveal(tool, nsc::ALICE, f2.data(), 2+24, 0);
    reveal(tool, nsc::ALICE, ret_s.data(), 1, 0);
    reveal(tool, nsc::ALICE, f1.data(), (9+2)+25, 0);

    // Extend g3^2 from 2+24 bits to (2+16+11)+24 bits. Recall that g3^2 <= g2^2 <= 1, so
    // the 2nd integral bit of g3^2 is always 0.
    // In parallel we choose between ret_m and -ret_m according to the modified exponent sign
    // to obtain |x.e - 127 + xm_geq_3d2|.
    tool->setup_rOT_threads(sz, 1);
    tool->set_task(0, 0, [tool, sz, &f2](int tt, int tid){
        f2 = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz, f2.data(), 2+24, 16+11,
            false)[0];});
    choices[0] = std::move(ret_m);
    choices[1] = std::vector<uint64_t>(sz);
    for (int i = 0; i < sz; i++) choices[1][i] = -choices[0][i];
    tool->setup_rOT_threads(sz, 0, 1, 0, 0, 1);
    tool->set_task(2, 1, [tool, sz, &choices, &exp_sign_and_zero, &ret_m](int tt, int tid){
        ret_m = bit_filter(tool, tid, choices, exp_sign_and_zero.data(),
            sz, 1, 9, false, 0);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, f2.data(), (2+16+11)+24, 0);
    reveal(tool, nsc::ALICE, ret_m.data(), 9, 0);

    // Compute the quadratic term of the log approximation, f2, as g2^2 * INV_3, which is a
    // lower approximation of (g2^2)/3. INV_3 is less than 1/3 and has 11 fractional bits, so
    // f2 is computed with (2+16)+(24+11) bits.
    for (int i = 0; i < sz; i++) f2[i] *= NSC_INV_3;
    reveal(tool, nsc::ALICE, f2.data(), (2+16)+(24+11), 0);

    // Compute f = f0 + f1*2^-9 + f2*2^-16, with 2+(30+21) bits
    std::vector<uint64_t> f(sz);
    for (int i = 0; i < sz; i++) {
        f[i] = (f0[i] << (21+4)) + (f1[i] << (21-4)) + f2[i];
    }
    reveal(tool, nsc::ALICE, f.data(), 2+(30+21), 0);

    // Truncate f to 2+30 bits. Notice that f < 2, so the 2nd integral bit is always 0. Let e0
    // be 2^-26 if x.m < 3/2 (which implies that z >= 0) or 1.016*2^-26 if x.m >= 3/2 (which
    // implies that z <= 0). After truncation, f approximates |(2^8)*log(1 + z*2^-8)/z| with an
    // absolute error, e1, less than
    // e0 + (2^-16)*(2^-11 + (2^-11 + 2^-24)/3 + (2^-11 + 2^-24)*2^-11) + 2^-30
    // (recall that g2^2 <=1 and INV_3 <= 1/3). This implies that
    // e1 < e0 + 1.459*2^-27.
    block_bits = {7, 7, 7};
    truncate_bits_inplace(tool, f.data(), sz, 2+(30+21), block_bits, f.data());

    // Compute t3 = (g2*2^-8)*f + t1, with 0+63 bits. First we compute t2 = (g2*2^-8)*f (and
    // store it in 't3'). t2 approximates |log(1 + z*2^-8)| with an absolute error, e2, less
    // than 2^-8*|z|*(e0 + 1.459*2^-27) < 2^-8*|z|*1.746*2^-26. The relative error of t2,
    // denoted as e3, is less than
    // (2^-26 + 1.459*2^-27)/(1 - 2^-9 + 2^-16/3 - 2^-26) < 1.733*2^-26 when x.m < 3/2 or
    // (1.016*2^-26 + 1.459*2^-27) < 1.746*2^-26 when x.m >= 3/2.
    // setup_rOT_mul(tool, 0, sz, 0+63, 2+25, 2+30);
    // std::vector<uint64_t> t3 = mantissa_mul<uint64_t>(tool, 0, g2.data(), f.data(), sz, 0+63,
    //     2+25, false, 2+30, false);
    // reveal(tool, nsc::ALICE, t3.data(), 0+63, 0);
    std::vector<uint64_t> t3 = mantissa_mul_blocks<3,uint64_t>(tool, g2.data(), f.data(), sz,
        0+63, 2+25, false, 2+30, false);

    // Compute t3 = t2 + t1, with 0+63 bits. Notice that t3 <= |log(x.m/2)| if x.m >= 3/2,
    // and t3 <= |log(x.m)| otheriwse. Thus t3 <= max{log(1.5), -log(0.75)} < 0.5, so the 63rd
    // bit of t3 is always 0.
    // The absolute error of t1 is no more than 2^-36 if t1 != 0, or 0 otherwise. The absolute
    // error of t2 is less than |z|*1.746*2^-34. Thus the absolute error of the t3 is less than
    // 2^-36*(t1 != 0) + |z|*1.746*2^-34.
    for (int i = 0; i < sz; i++) t3[i] += (t1[i] << (63-36));
    reveal(tool, nsc::ALICE, t3.data(), 0+63, 0);

    // By construction, if t1 > 0 then t1 >= 2^-10 and so t3 >= 2^-10. If t1 = 0 then b10
    // (or b11) is 0, and thus if g2 != 0 then g2 = (x.m - 1)*2^8 >= 2^-15 if x.m < 3/2, or
    // g2 = (1 - x.m/2)*2^8 >= 2^-16 if x.m >= 3/2. The smallest value that f can take is
    // 1 - 2^-9 + 2^-16/3 - 2^-26 if x.m < 3/2, or 1 if x.m >= 3/2. Thus the smallest non-zero
    // value that t2 can take when t1 = 0, is (2^-23)*(1 - 2^-9 + 2^-16/3 - 2^-26) if x/m < 3/2
    // or 2^-24 if x.m >= 3/2. We conclude that if t2 > 0 then t2 >= 2^-24, which means that if
    // t3 > 0 then t3 >= min{2^-10, 2^-24} = 2^-24.
    // We truncate t3 to 0+(24+28) bits. This introduces an additional absolute error less than
    // 2^-52, for a total of 2^-36*(t1 != 0) + |z|*1.746*2^-34 + 2^-52.
    // To analyze the relative error first recall that t1 has 36 fractional bits and if t1 != 0
    // then t1 >= 2^-10. Thus the relative error of t1 is less than 2^-26. As t1 and t2 have
    // the same sign, the relative error of t3 is less than max{2^-26, e3} = e3. If x.m < 3/2
    // then t3 >= (2^-23)*(1 - 2^-9 + 2^-16/3 - 2^-26), and the relative error after truncation
    // is less than 1.733*2^-26 + 2^-29/(1 - 2^-9 + 2^-16/3 - 2^-26) < 1.859*2^-26. If
    // x.m >= 3/2 then t3 >= 2^-24, and the relative error after truncation is less than
    // 1.746*2^-26 + 2^-28 = 1.996*2^-26. In general, the relative error of t3 is less than
    // 1.996*2^-26.
    //
    // In parallel, we extend ret_m from 9+0 bits to (27+7)+0 bits. Recall that ret_m <= 128,
    // so its 9th bit is always 0.
    tool->setup_rOT_threads(sz, 0, 0, 0, 0, 0, 1);
    tool->set_task(1, 2, [tool, sz, &ret_m](int tt, int tid){
        ret_m = fast_carry_ext<uint64_t,uint64_t>(tool, tt, tid, sz, ret_m.data(),
            9+0, 27+7-9, false)[0];});
    block_bits = {6, 5};
    truncate_bits_inplace(tool, t3.data(), sz, 0+63, block_bits, t3.data());
    reveal(tool, nsc::ALICE, ret_m.data(), (27+7)+0, 0);

    // Approximate w*log(2), where w is store in ret_m, by w*LOG_2. As 0.5 <= log(2) < 1 and
    // LOG_2 is a 27 fractional bit under-approximation of log(2), the relative error of using
    // w*LOG_2 instead of w*log(2) is w*(log(2)-LOG_2) <= w*0.745*2^-27. We also need 27
    // fractional bits to store the product. As w <= 128 then w*LOG_2< 128, we can compute the
    // product with 7+27 bits and an absolute error no more than
    // w*(log(2)-LOG_2) < w*0.745*2^-27.
    for (int i = 0; i < sz; i++) ret_m[i] *= NSC_LOG_2;
    reveal(tool, nsc::ALICE, ret_m.data(), 7+27, 0);

    // The magnitude of the output is computed as ret_m +- t3. Hence, the absolute error,
    // denoted as e4, is less than w*0.745*2^-27 + 2^-36*(t1 != 0) + |z|*1.746*2^-34 + 2^-52.

    // First we extend t3 from 0+(24+28) to 7+52 bits (recall that the leftmost fractional bit
    // of t3 is always 0).
    tool->setup_rOT_threads(sz, 1);
    t3 = fast_carry_ext<uint64_t,uint64_t>(tool, 0, 0, sz, t3.data(), 0+(24+28), 7, false)[0];
    reveal(tool, nsc::ALICE, t3.data(), 7+52, 0);

    // If ret_m != 0 we have by construction that ret_m > t3 and ret_s is the sign of the
    // modified exponent. In this case we do an addition iff 'ret_s' matches the sign bit of the
    // modified mantissa's logarithm (which is simply 'xm_geq_3d2'). If ret_m = 0 then we do an
    // addition iff the sign bit of the mantissa's logarithm (that is, 'xm_geq_3d2') is zero.
    // In this case 'ret_s' is zero, and so it matches 'xm_geq_3d2' whenever we have to do an
    // addition.
    // We compute both |ret_m + t3| and |ret_m - t3| with 7+51 bits, we choose the right value
    // using 'ret_s' ^ 'xm_geq_3d2' (we choose the addition iff the XOR is false), and we call
    // this value t4 (even though we will store the result in 'ret_m'). Notice that the maximum
    // value that t4 can take is 128*log(2) + log(1.5) < 128, so there is no overflow. If
    // ret_m != 0 then the smallest value that t4 can take is LOG_2 - log(1.5) >= 2^-24. If
    // ret_m = 0 then t4 = t3. Recall that if t3 != 0 then t3 >= 2^-24. We conclude that if
    // t4 != 0 then t4 >= 2^-24.
    choices[1] = std::vector<uint64_t>(sz); // 'choices[1]' memory was moved before
    for (int i = 0; i < sz; i++) {
        uint64_t val = (ret_m[i] << (52-27));
        choices[0][i] = val + t3[i];
        choices[1][i] = val - t3[i];
        choice_vec[i] = ret_s[i] ^ xm_geq_3d2[i];
    }
    tool->setup_rOT_threads(sz, 1, 0, 0, 1);
    ret_m = bit_filter(tool, 0, choices, choice_vec.data(), sz, 1, 7+52, true, 0); // t4
    reveal(tool, nsc::ALICE, ret_m.data(), 7+52, 0);

    // Truncate t4 (stored in ret_m) from 7+52 to 7+24 bits. If t4 != 0 then t4 >= 2^-24, so
    // the MSBET1 of t4, if it exists, must be in the first 7+24 bits.
    std::vector<uint64_t> t4_truncated(sz);
    block_bits = {7, 7, 7, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, 7+52, block_bits, t4_truncated.data(),
        less_comm);

    // Compute the MSBET1 of t4 (truncated). Recall that t4 has 31 bits after truncation.
    block_bits = {8, 8, 8, 7};
    auto out2 = get_msbet1<false>(tool, t4_truncated, block_bits)[0];
    // Store MSBET1 and existence flags as a vector of uint8_t
    // TODO: Use 'reserve' to allocate vector space instead of initializing, as this calls
    // the type initializer to write in each vector element unnecessarily. Do this change for
    // every vector doing unnecessary initialization in the whole library. Nested vector are
    // more delicate. In general, all levels but the lowest one require proper initialization.
    // When using 'reserve' the size of the vector does not change, so assignments must be done
    // via 'push_back()'. I don't know anymore if this is worth it.
    std::vector<uint8_t> msbet1; msbet1.reserve(sz);
    for (int i = 0; i < sz; i++) msbet1.push_back(out2[i]); // TODO: use 'emplace' instead?

    // Shift the extended mantissa (t4) so that the MSBET1 is in the 58th bit.
    // The shifting process is equivalent to multiplying by a power 2, including the error.
    // Assuming that t4 != 0, then the absolute error after shifting, denoted as e5, is equal
    // to 2^-p*e4, where p = floor(log2(t4)).
    // To compute the error after shifting we consider 3 cases:
    // 1. w != 0: This means that t4 >= LOG_2 - log(1.5) >= 2^-2, so p >= -2. Thus we write
    //    e5 < 2^-p*w*0.745*2^-27 + 2^-p*(2^-36*(t1 != 0) + |z|*1.746*2^-34 + 2^-52)
    //    e5 < (2^-p*w)*0.745*2^-27 + 2^-34 + 1.746*2^-32 + 2^-50
    //    Recall that t4 = w*LOG_2 +- t3 >= w*LOG_2 - log(1.5) when w > 0, hence
    //    2^-p*w <= 2^(-floor(log2(w*LOG_2 - log(1.5))))*w, w \in [1, 128]
    //    As w is an integer, it is easy to compute that the maximum of the rhs in the
    //    inequality is 4, so
    //    e5 < 0.745*2^-25 + 2^-34 + 1.746*2^-32 + 2^-50 < 0.191*2^-23
    // 2. w = 0 and t1 != 0: This means that t4 = t3 >= t1 >= 2^-10, so p >= -10. In this case
    //    we bound e5 in terms of the relative error of t3:
    //    e5 < 2^-p*t3*1.996*2^-26
    //    As t1 != 0 then t3 > 0, and we compute that
    //    2^-p*t3 = 2^(-floor(log2(t3)))*t3, t3 >= 2^-10
    //    It is easy to show that the rhs in the inequality is bounded by 2, so
    //    e5 < 1.996*2^-25 = 0.499*2^-23
    // 3. w = 0 and t1 = 0: This means that t4 = t2. As have assumed that t4 != 0, then t2 != 0.
    //    This means that t4 = t2 >= 2^-24, so p >= -24. Thus we write
    //    e5 < 2^-p*(2^-36*(t1 != 0) + |z|*1.746*2^-34 + 2^-52)
    //    e5 < (2^-p*2^-8*|z|)*1.746*2^-26 + 2^-28
    //    Notice that:
    //    |log(1 + z*2^-8)| >= t2 = 2^-8*|z|*f > |log(1 + z*2^-8)| - 2^-8*|z|*1.746*2^-26.
    //    As t2 != 0 then |z| > 0. Moreover, the minimum non-zero value that |z| can take is
    //    2^-25, hence
    //    2^-p*2^-8*|z| <= 2^(-floor(log2(|log(1 + z*2^-8)| - 2^-8*|z|*1.746*2^-26)))*2^-8*|z|,
    //    for z such that |z| \in [2^-25, 1].
    //    As |log(1+x)/x| - 1.746*2^-26 \in (0.5, 2) for all x \in [-2^-8, 2^-8], we can show
    //    that the rhs in the inequality is bounded by 2, so
    //    e5 < 1.746*2^-25 + 2^-28 < 0.468*2^-23
    // For all cases we have that e5 < 0.499*2^-23.

    // First we compute all possible shifts.
    int kmax = 31 + 1;
    choices = std::vector<std::vector<uint64_t>>(kmax);
    for (int k = 0; k < kmax; k++) {
        choices[k] = std::vector<uint64_t>(); choices[k].reserve(sz);
        if (k == 0){
            // The mantissa is zero, but the 59th bit must be identically 1, so we set that bit
            // to 1 and the rest to zero.
            uint64_t m_ext_i = (tool->party == nsc::ALICE) ? (uint64_t(1) << (59-1)) : 0;
            for (int i = 0; i < sz; i++) choices[k].push_back(m_ext_i);
        } else {
            for (int i = 0; i < sz; i++) choices[k].push_back(ret_m[i] << (31 - k));
        }
    }
    // Then we choose the correct shift among all possibilities (as additive shares), and in
    // parallel we convert the XOR shares of the shift amount to 9-bit additive shares.
    std::vector<uint64_t> shifts;
    tool->setup_rOT_threads(sz, 5, 0, 0, 5, 5);
    tool->set_task(2, 0, [tool, sz, &choices, &msbet1, &ret_m](int tt, int tid){
        ret_m = bit_filter(tool, tid, choices, msbet1.data(), sz, 5, 59, true, 0);});
    tool->set_task(1, 1, [tool, sz, &msbet1, &shifts](int tt, int tid){
        shifts = LUT_private_fun(tool, tt, tid, tool->tables.identity_table,
            msbet1.data(), sz, 5, 9, 0, true, false);});
    tool->run_tasks();
    // Compute the output exponents from the MSBET1 (stored as additive shares in 'shifts').
    if (tool->party == nsc::ALICE) for (int i = 0; i < sz; i++) shifts[i] += (127 - 25);
    reveal(tool, nsc::ALICE, ret_m.data(), 59, 0);
    reveal(tool, nsc::ALICE, shifts.data(), 9, 0);

    // Round ret_m from 59 bits to 24 bits. To do this we add 2^(59-25) to ret_m and then we
    // truncate 59-24 = 35 bits. The rounding introduces an absolute error no more than 2^-24,
    // for a total less than 0.999*2^-23.
    // First we add 2^(59-25) to ret_m and then truncate 28 bits.
    if (tool->party == nsc::ALICE)
        for (int i = 0; i < sz; i++) ret_m[i] += (uint64_t(1) << (59 - 25));
    block_bits = {7, 7, 7, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, 59, block_bits, ret_m.data(), less_comm);

    // Now we truncate the remaining 7 bits. In parallel we compute the output flags.
    std::vector<uint64_t> carry_bits;
    std::vector<uint8_t> ret_flags; ret_flags.reserve(sz);
    uint64_t bit7_mask = (1 << 7) - 1;
    for (int i = 0; i < sz; i++) choice_vec[i] = (ret_m[i] & bit7_mask);
    for (int i = 0; i < sz; i++) {
        ret_flags.push_back(((ret_s[i] & 1) << 4) | ((x.zb[i] & 1) << 3) |
            ((x.ib[i] & 1) << 2) | ((x.nb[i] & 1) << 1) |(x.s[i] & 1));
    }
    tool->setup_rOT_threads(sz, 5, 0, 0, 7);
    tool->set_task(0, 0, [tool, sz, &ret_flags](int tt, int tid){
        ret_flags = LUT_private_fun(tool, tt, tid, tool->tables.log_flags_table,
            ret_flags.data(), sz, 5, 3, 3, true, false);});
    tool->set_task(1, 0, [tool, sz, &choice_vec, &carry_bits](int tt, int tid){
        // TODO: make a function for 1-block truncation.
        carry_bits = LUT_private_fun(tool, tt, tid, tool->tables.carry_bit_tables[7-1],
            choice_vec.data(), sz, 7, 59-28, 0, false, true);});
    tool->run_tasks();
    for (int i = 0; i < sz; i++) ret_m[i] = (ret_m[i] >> 7) + carry_bits[i];
    reveal(tool, nsc::ALICE, ret_m.data(), 24, 0);
    reveal(tool, nsc::ALICE, ret_flags.data(), 3, 3);

    // Check for carryover. The rounding may have caused overflow, in which case the 24th bit
    // of 'ret_m' will be zero. If this happens, the mantissa is simply 2^23 and we must add 1
    // to the output exponent. First, we truncate 'ret_m' to 1 bit and store the result in
    // 'choice_vec'.
    block_bits = {8, 8, 7};
    truncate_bits_inplace(tool, ret_m.data(), sz, 24, block_bits, choice_vec.data());

    // Next we choose the appropriate exponents and mantissas
    std::vector<std::vector<uint64_t>> ret_m_choices(2);
    ret_m_choices[0] = std::vector<uint64_t>(); ret_m_choices[0].reserve(sz);
    ret_m_choices[1] = std::move(ret_m);
    choices = std::vector<std::vector<uint64_t>>(2);
    choices[0] = std::vector<uint64_t>(); choices[0].reserve(sz);
    choices[1] = std::move(shifts);
    uint64_t add_one = (tool->party == nsc::ALICE) ? 1 : 0;
    for (int i = 0; i < sz; i++) {
        choices[0].push_back(choices[1][i] + add_one);
        ret_m_choices[0].push_back(add_one << 23);
    }
    tool->setup_rOT_threads(sz, 1, 1, 0, 1, 1);
    tool->set_task(2, 0, [tool, sz, &choices, &choice_vec, &shifts](int tt, int tid){
        shifts = bit_filter(tool, tid, choices, choice_vec.data(), sz, 1, 9, false, 0);});
    tool->set_task(2, 1, [tool, sz, &ret_m_choices, &choice_vec, &ret_m](int tt, int tid){
        ret_m = bit_filter(tool, tid, ret_m_choices, choice_vec.data(), sz, 1, 24, false, 0);});
    tool->run_tasks();
    reveal(tool, nsc::ALICE, ret_m.data(), 24, 0);
    reveal(tool, nsc::ALICE, shifts.data(), 9, 0);

    // Create output variable and return it
    // The zero flag of the computed logarithm is the existence flag of the MSBET1 flipped
    uint8_t flip_bit = (tool->party == nsc::ALICE) ? 1 : 0;
    F32Array ret(sz);
    for (int i = 0; i < sz; i++) {
        uint8_t ret_flags_i = ret_flags[i];
        ret.s[i] = ret_flags_i & 1;
        ret_flags_i >>= 1;
        ret.nb[i] = ret_flags_i & 1;
        ret_flags_i >>= 1;
        ret.ib[i] = ret_flags_i & 1;
        ret_flags_i >>= 1;
        ret.zb[i] = ((msbet1[i] >> 5) & 1) ^ flip_bit;
        ret.m[i] = ret_m[i] & m_mask;
        ret.e[i] = shifts[i] & e_mask;
    }

    return ret;
}

} // namespace nsc
