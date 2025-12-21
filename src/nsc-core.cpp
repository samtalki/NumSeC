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

#include "nsc-core.h"
#include "nsc-reveal.h"
#include <utility>
// WARN: The only functions that can be safely executed concurrently are those that use OT at
// most once.
// TODO: Remove 'reveal' function calls from any function that may be used by a thread, as the
// 'reveal' function itself also invokes threads.

namespace nsc {

F32Array input(NSCtool *tool, int party_, int sz, float* data_) {
    assert(party_ == nsc::ALICE || party_ == nsc::BOB || party_ == nsc::PUBLIC);
    bool is_locally_public_ = (party_ == nsc::PUBLIC && tool->party == PUBLIC_PROVIDER) ||
        tool->party == party_;
    F32Array ret(sz, is_locally_public_);
    uint32_t m_mask = (1 << 23) - 1; // 'float' uses 23 bits for mantissa
    uint32_t e_mask = (1 << 8) - 1; // 'float' uses 8 bits for exponent
    if (is_locally_public_) {
        uint32_t data_int_i;
        for (int i = 0; i < sz; i++) {
            // We assume that 'float' follows the IEEE754 format, which should always be true.
            // Cast pointers as 'char*' to satisfy strict aliasing.
            memcpy((char*)(&data_int_i), (char*)(&(data_[i])), sizeof(float));
            ret.s[i] = (data_int_i >> 31) & 1;
            ret.m[i] = data_int_i & m_mask;
            ret.e[i] = (data_int_i >> 23) & e_mask;
            ret.nb[i] = (ret.e[i] == 255) & (ret.m[i] != 0);
            ret.ib[i] = (ret.e[i] == 255) & (ret.m[i] == 0);
            // We do not support subnormal numbers; they are mapped to zero.
            ret.zb[i] = (ret.e[i] == 0);
            // Now we modify the mantissa by explicitly storing the digit before the binary
            // point. This digit is always 1 unless the number is zero (or subnormal, but we do
            // not support that), but we have a flag for this case so we can always store 1 and
            // correct when executing functions.
            ret.m[i] |= (1 << 23);
        }
    } else {
        memset(ret.s, 0, sz * sizeof(uint8_t));
        memset(ret.nb, 0, sz * sizeof(uint8_t));
        memset(ret.ib, 0, sz * sizeof(uint8_t));
        memset(ret.zb, 0, sz * sizeof(uint8_t));
        memset(ret.m, 0, sz * sizeof(uint32_t));
        memset(ret.e, 0, sz * sizeof(uint16_t));
    }
    return ret;
}


BoolArray input(NSCtool *tool, int party_, int sz, bool* data_) {
    assert(party_ == nsc::ALICE || party_ == nsc::BOB || party_ == nsc::PUBLIC);
    bool is_locally_public_ = (party_ == nsc::PUBLIC && tool->party == PUBLIC_PROVIDER) ||
        tool->party == party_;
    BoolArray ret(sz, is_locally_public_);
    if (is_locally_public_) {
        for (int i = 0; i < sz; i++) ret.data[i] = data_[i];
    } else {
        memset(ret.data, 0, sz * sizeof(uint8_t));
    }
    return ret;
}


BoolArray bool_input(NSCtool *tool, int party_, int sz, uint8_t* data_) {
    assert(party_ == nsc::ALICE || party_ == nsc::BOB || party_ == nsc::PUBLIC);
    bool is_locally_public_ = (party_ == nsc::PUBLIC && tool->party == PUBLIC_PROVIDER) ||
        tool->party == party_;
    BoolArray ret(sz, is_locally_public_);
    if (is_locally_public_) {
        for (int i = 0; i < sz; i++) ret.data[i] = data_[i] & 1;
    } else {
        memset(ret.data, 0, sz * sizeof(uint8_t));
    }
    return ret;
}


F32Array output_unsafe(NSCtool *tool, int party_, const F32Array& x) {
    // WARN: If 'party_== nsc::PUBLIC' then the output shares cannot be used for secure
    // operations!!!
    int sz = x.size;
    F32Array ret(sz, party_ == nsc::PUBLIC || party_ == tool->party, party_ != nsc::PUBLIC);
    //TODO: we're sending 8 bits per flag, when we could send all flags and the sign bit in a
    // single byte.
    tool->set_task(0, 0, [tool, party_, sz, &x, &ret](int tt, int tid){
        if (party_ != nsc::BOB) {
            IOPack *fp_op = tool->iopack[tt][tid];
            if (tool->party == nsc::ALICE) {
                fp_op->recv_data(ret.s, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.nb, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.ib, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.zb, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.m, sz * sizeof(uint32_t));
                fp_op->recv_data(ret.e, sz * sizeof(uint16_t));
            } else { // tool->party == nsc::BOB
                fp_op->send_data(x.s, sz * sizeof(uint8_t));
                fp_op->send_data(x.nb, sz * sizeof(uint8_t));
                fp_op->send_data(x.ib, sz * sizeof(uint8_t));
                fp_op->send_data(x.zb, sz * sizeof(uint8_t));
                fp_op->send_data(x.m, sz * sizeof(uint32_t));
                fp_op->send_data(x.e, sz * sizeof(uint16_t));
            }
        };});
    tool->set_task(0, 1, [tool, party_, sz, &x, &ret](int tt, int tid){
        if (party_ != nsc::ALICE) {
            IOPack *fp_op = tool->iopack[tt][tid];
            if (tool->party == nsc::ALICE) {
                fp_op->send_data(x.s, sz * sizeof(uint8_t));
                fp_op->send_data(x.nb, sz * sizeof(uint8_t));
                fp_op->send_data(x.ib, sz * sizeof(uint8_t));
                fp_op->send_data(x.zb, sz * sizeof(uint8_t));
                fp_op->send_data(x.m, sz * sizeof(uint32_t));
                fp_op->send_data(x.e, sz * sizeof(uint16_t));
            } else { // tool->party == nsc::BOB
                fp_op->recv_data(ret.s, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.nb, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.ib, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.zb, sz * sizeof(uint8_t));
                fp_op->recv_data(ret.m, sz * sizeof(uint32_t));
                fp_op->recv_data(ret.e, sz * sizeof(uint16_t));
            }
        };});
    tool->run_tasks();
    if (x.is_locally_public) {
        ret = x;
    } else if (ret.is_locally_public) {
        uint32_t m_mask_ = (1 << 24) - 1; // 'F32Array' uses 24 bits for mantissa
        uint16_t e_mask_ = (1 << 9) - 1; // 'F32Array' uses 9 bits for exponent
        for (int i = 0; i < sz; i++) {
            ret.s[i] ^= x.s[i];
            ret.nb[i] ^= x.nb[i];
            ret.ib[i] ^= x.ib[i];
            ret.zb[i] ^= x.zb[i];
            ret.m[i] = (ret.m[i] + x.m[i]) & m_mask_;
            ret.e[i] = (ret.e[i] + x.e[i]) & e_mask_;
        }
    } else {
        memset(ret.s, 0, sz * sizeof(uint8_t));
        memset(ret.nb, 0, sz * sizeof(uint8_t));
        memset(ret.ib, 0, sz * sizeof(uint8_t));
        memset(ret.zb, 0, sz * sizeof(uint8_t));
        memset(ret.m, 0, sz * sizeof(uint32_t));
        memset(ret.e, 0, sz * sizeof(uint16_t));
    }
    if (ret.is_locally_public) ret.party = nsc::PUBLIC; // only matters for Julia API
    return ret;
}


BoolArray output(NSCtool *tool, int party_, const BoolArray& x) {
    // WARN: If 'party_== nsc::PUBLIC' then the output shares cannot be used for secure
    // operations!!!
    int sz = x.size;
    BoolArray ret(sz, party_ == nsc::PUBLIC || party_ == tool->party,
        party_ != nsc::PUBLIC);
    //TODO: we're sending 8 bits per flag, when we could send all flags and the sign bit in a
    // single byte.
    tool->set_task(0, 0, [tool, party_, sz, &x, &ret](int tt, int tid){
        if (party_ != nsc::BOB) {
            IOPack *fp_op = tool->iopack[tt][tid];
            if (tool->party == nsc::ALICE) {
                fp_op->recv_data(ret.data, sz * sizeof(uint8_t));
            } else { // tool->party == nsc::BOB
                fp_op->send_data(x.data, sz * sizeof(uint8_t));
            }
        };});
    tool->set_task(0, 1, [tool, party_, sz, &x, &ret](int tt, int tid){
        if (party_ != nsc::ALICE) {
            IOPack *fp_op = tool->iopack[tt][tid];
            if (tool->party == nsc::ALICE) {
                fp_op->send_data(x.data, sz * sizeof(uint8_t));
            } else { // tool->party == nsc::BOB
                fp_op->recv_data(ret.data, sz * sizeof(uint8_t));
            }
        };});
    tool->run_tasks();
    if (x.is_locally_public) {
        ret = x;
    } else if (ret.is_locally_public) {
        for (int i = 0; i < sz; i++) ret.data[i] ^= x.data[i];
    } else {
        memset(ret.data, 0, sz * sizeof(uint8_t));
    }
    if (ret.is_locally_public) ret.party = nsc::PUBLIC; // only matters for Julia API
    return ret;
}


std::vector<float> get_float32(const F32Array &x) {
    // We assume that 'float' follows the IEEE754 format, which should always be true
    assert(x.is_locally_public);
    int sz = x.size;
    std::vector<float> ret(sz);
    uint32_t m_mask = (1 << 23) - 1; // 'float' uses 23 bits for mantissa
    uint16_t e_mask = (1 << 8) - 1; // 'float' uses 8 bits for exponent
    uint8_t s_i;
    uint16_t e_i;
    uint32_t m_i, ret_int_i;
    for (int i = 0; i < sz; i++) {
        s_i = x.s[i] & 1;
        e_i = x.e[i] & e_mask;
        m_i = x.m[i] & m_mask;
        // Handle the spacial cases: NaN, inf and zero, in that order
        if (x.nb[i] == 1) {
            e_i = 255;
            m_i = 1; // non-zero mantissa to make sure the float is interpreted as NaN
        } else if (x.ib[i] == 1) {
            e_i = 255;
            m_i = 0;
        } else if (x.zb[i] == 1) {
            e_i = 0;
            m_i = 0;
        }
        // Build the floating point number in 32-bit integer form, then we just convert types.
        ret_int_i = (s_i << 31) | (e_i << 23) | m_i;
        // Cast pointers as 'char*' to satisfy strict aliasing.
        // TODO: avoid violating strict aliasing over the rest of the code.
        memcpy((char*)(&(ret[i])), (char*)(&ret_int_i), sizeof(float));
    }
    return ret;
}


std::vector<uint8_t> get_bool(const BoolArray &x) {
    assert(x.is_locally_public);
    int sz = x.size;
    std::vector<uint8_t> ret(sz);
    for (int i = 0; i < sz; i++) ret[i] = x.data[i] & 1;
    return ret;
}


template <int n_subLUT_, typename TT, typename TI, typename TO>
void get_LUT_shares(const std::vector<TT> &spec_vec, const TI* z, TO** spec, TO *ret,
    uint64_t z_size, uint64_t n_spec, uint8_t z_bits, uint8_t xor_bits, uint8_t add1_bits,
    uint64_t add2_mask, uint64_t ret_mask, bool xor_in = false, bool carry_bit = false) {
    constexpr uint64_t n_subLUT = n_subLUT_;
    constexpr bool multi_LUT = !std::is_same_v<TT, TO>;
    uint64_t z_mask = (z_bits==8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1)<<z_bits) - 1);
    uint64_t xor_mask = (xor_bits==8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1)<<xor_bits) - 1);
    uint64_t add1_mask = (add1_bits==8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1)<<add1_bits) - 1);
    // Generate random shares for this party's output
    emp::PRG prg;
    prg.random_data(ret, z_size*n_subLUT * sizeof(TO));
    // Compute shares for the other party's output
    bool z_provided = (z != nullptr);
    for (uint64_t i = 0; i < z_size; i++) {
        uint64_t z_i = z_provided ? uint64_t(z[i]) : 0;
        for (uint64_t k = 0; k < n_subLUT; k++) {
            spec[i*n_subLUT+k] = new TO[n_spec];
            ret[i*n_subLUT+k] &= ret_mask;
            uint64_t ind_j;
            for (uint64_t j = 0; j < n_spec; j++) {
                // j does not need to be masked, as it is always in range
                if (xor_in) {
                    ind_j = (z_i & z_mask) ^ j;
                } else if (carry_bit) {
                    ind_j = (z_i & z_mask) + j;
                } else {
                    ind_j = (z_i + j) & z_mask;
                }
                uint64_t spec_data;
                if constexpr(multi_LUT) {
                    spec_data = (*(spec_vec[ind_j + (k << z_bits)]))[i];
                } else {
                    spec_data = spec_vec[ind_j + (k << z_bits)];
                }
                uint64_t ret_data = ret[i+k];
                uint64_t spec_data_xor = spec_data & xor_mask;
                uint64_t ret_data_xor = ret_data & xor_mask;
                spec_data >>= xor_bits;
                ret_data >>= xor_bits;
                uint64_t spec_data_add1 = spec_data & add1_mask;
                uint64_t ret_data_add1 = ret_data & add1_mask;
                spec_data >>= add1_bits;
                ret_data >>= add1_bits;
                uint64_t spec_data_add2 = spec_data & add2_mask;
                uint64_t ret_data_add2 = ret_data & add2_mask;
                // The first 'xor_bits' bits of the output are XOR-shared. The next 'add1_bits'
                // form an additive share, and the remaining bits form a different, independent
                // additive share.
                spec[i*n_subLUT+k][j] =
                    (((spec_data_add2 - ret_data_add2) & add2_mask) << (xor_bits+add1_bits)) |
                    (((spec_data_add1 - ret_data_add1) & add1_mask) << xor_bits) |
                    (spec_data_xor ^ ret_data_xor);
            }
        }
    }
}


template <typename TO, typename TI>
std::vector<TO> LUT_private_fun(NSCtool *tool, int tt, int tid,
    const std::vector<TO> &spec_vec, TI* z, int z_size, uint8_t z_bits, uint8_t ret_bits,
    uint8_t xor_bits, bool xor_in, bool carry_bit, uint8_t add1_bits,
    const std::vector<TO> *spec_vec_2, int spec_2_size) {
    // Evaluate a function of the form f(w), where f is a nsc::PUBLIC function given as the LUT
    // 'spec_vec', w is the input given as secret shares. The function output is secret shared.
    // The first 'xor_bits' bits of the output are XOR-shared, and the remaining bits are
    // additive-shared. Lastly, z is the input share provided by the local party.
    // The 'xor_in' flag indices whether the input shares are XOR-based or additive-based. The
    // 'carry_bit' flag dictates whether the carry bit of the input additive shares is part of
    // the function input or not. If so, the effective bitlength of z is increased by 1,
    // without increasing communication. This is because even though the LUT has b+1 inputs
    // bits, the additive shared have only b bits. Thus, for a fixed shared of nsc::ALICE, there
    // are only 2^b LUT entries that Bob can chosse from. We call this the carry bit trick.
    // It is also possible to specify a second LUT 'spec_vec_2'. In that case we use the first
    // LUT for the first 'z_size - spec_2_size' elements of the inputs, and we use the second
    // LUT for the remaining 'spec_2_size' elements.
    //WARN: This function only works if 'T' is an unsigned integer type of no more
    // than 64 bits.
    //WARN: the LUTs must be square and have rows/columns no less than "1<<x_bits".
    // assert(tt == 0 || tt == 1);
    assert(8*sizeof(TI) <= 64 && 8*sizeof(TO) <= 64);
    assert(z_size > 0);
    assert(0 < z_bits && z_bits <= nsc::OT_BW_X);
    assert(!xor_in || (xor_in && !carry_bit));
    int n_spec = (1 << z_bits);
    if (carry_bit) {
        assert(2*n_spec <= spec_vec.size());
        if (spec_vec_2 != nullptr) assert(2*n_spec <= spec_vec_2->size());
    } else {
        assert(n_spec <= spec_vec.size());
        if (spec_vec_2 != nullptr) assert(n_spec <= spec_vec_2->size());
    }
    if (spec_vec_2 == nullptr) {
        assert(spec_2_size == 0);
    } else {
        assert(0 <= spec_2_size && spec_2_size <= z_size);
    }
    int spec_1_size = z_size - spec_2_size;
    assert(z_bits <= 8*sizeof(TI) && ret_bits <= 8*sizeof(TO));
    assert(xor_bits + add1_bits <= ret_bits);
    uint8_t add2_bits = ret_bits - xor_bits - add1_bits;
    auto mask_fun = [](auto x){
        return (x==8*sizeof(uint64_t)) ? -uint64_t(1) : ((uint64_t(1)<<x) - 1);};
    uint64_t ret_mask = mask_fun(ret_bits);
    uint64_t add2_mask =  mask_fun(add2_bits);
    uint64_t xor_mask =  mask_fun(xor_bits);

    vector<TO> ret(z_size);
    if (tool->is_sender[tt][tid]) { // local party is the sender
        // Compute shares of the LUT entries
        TO **spec;
        spec = new TO *[z_size];
        if (spec_1_size > 0) {
            get_LUT_shares<1>(spec_vec, z, spec, ret.data(), spec_1_size, n_spec, z_bits,
            xor_bits, add1_bits, add2_mask, ret_mask, xor_in, carry_bit);
        }
        if (spec_2_size > 0) {
            // TODO: use spans instead of flimsy pointer operations
            get_LUT_shares<1>(*spec_vec_2, &(z[spec_1_size]), &(spec[spec_1_size]),
                &(ret.data()[spec_1_size]), spec_2_size, n_spec, z_bits, xor_bits, add1_bits,
                add2_mask, ret_mask, xor_in, carry_bit);
        }

        tool->fast_OT<TO,TI>(tt, tid, spec, nullptr, nullptr, z_size, z_bits, ret_bits);

        for (int i = 0; i < z_size; i++) delete[] spec[i];
        delete[] spec;
    } else { // local party is the receiver
        tool->fast_OT<TO,TI>(tt, tid, nullptr, z, ret.data(), z_size, z_bits, ret_bits);
    }

    return ret;
}


template <uint8_t z_bits, typename TO, typename TI>
std::pair<std::vector<std::vector<TO>>, std::vector<uint8_t>> LUT_large_fun(NSCtool *tool,
    const std::vector<TO> &spec_vec, TI* z, int z_size, uint8_t ret_bits, uint8_t xor_bits,
    uint8_t add1_bits, bool do_filter) {
    // WARN: This function uses 'fp_op_dir[0]' and 'fp_op_rev[0]'.
    // Implements 'LUT_private_fun' for b-bit additive-shared inputs, where 9<=b<=16. LUTs that
    // depend on the carry bit of additive shared cannot be used with this function, and the
    // output is completely additive-shared. The first 'xor_bits' bits of the output are
    // XOR-shared, the next 'add1_bits' form an independent additive share, and the remaining
    // bits form another independent additive share.
    // The large LUT in implemented by splitting the LUT into 2^8 subtables; the correct table
    // is chosen using the first 8 bits of the inputs, and secret shares are generated for each
    // party. The last bits of the input are used to choose the output by filtering the subLUT,
    // generating new shares in the process in order to allow secure composability.
    // If 'do_filter=true' then the filter step is skipped, and the function returns the
    // subLUTs and independent additive shares of the last bits of the inputs. The user must
    // perform filter step manually, but it can also execure other operations in parallel.
    // WARN: the LUT must be square and have rows/columns no less than "1<<x_bits".
    assert(z_size >= 0);
    int n_spec = (1 << 8);
    assert(9 <= z_bits && z_bits <= 16);
    assert(z_bits <= 8*sizeof(TI));
    assert((1 << z_bits) <= spec_vec.size());
    assert(ret_bits <= 8*sizeof(TO) && 8*sizeof(TO) <= 64);
    assert(xor_bits + add1_bits <= ret_bits);
    uint8_t add2_bits = ret_bits - xor_bits - add1_bits;
    int carry_bits = z_bits - 8;
    uint32_t z_mask = (1 << z_bits) - 1;
    auto mask_fun = [](auto x){
        return (x==8*sizeof(uint64_t)) ? -uint64_t(1) : ((uint64_t(1)<<x) - 1);};
    uint64_t bit8_mask = mask_fun(8);
    uint64_t ret_mask = mask_fun(ret_bits);
    uint64_t add2_mask = mask_fun(add2_bits);
    uint64_t xor_mask = mask_fun(xor_bits);
    uint64_t carry_mask = mask_fun(carry_bits);
    constexpr int n_subLUT = 1 << (z_bits - 8);
    int subLUT_size = z_size*n_subLUT;

    // Choose the sub-LUTs by casting them as entries of a larger LUT
    vector<uint8_t> z_carry(z_size);
    vector<TO> large_LUT_ret(subLUT_size);
    if (tool->party == nsc::ALICE) {
        // Compute shares of the LUT entries
        TO **spec;
        spec = new TO *[subLUT_size];
        get_LUT_shares<n_subLUT>(spec_vec, z, spec, large_LUT_ret.data(), z_size, n_spec,
            8, xor_bits, add1_bits, add2_mask, ret_mask);
        // Store the first 8 bits of z as a vector of uint8_t.
        vector<uint8_t> z_first8bits(z_size);
        for (int i = 0; i < z_size; i++) z_first8bits[i] = z[i] & bit8_mask;

        // We set two parallel OTs of different size.
        tool->setup_rOT_threads(subLUT_size, 8);
        tool->setup_rOT_threads(z_size, 0, 0, 0, 8);
        tool->set_task(0, 0, [tool, &spec, subLUT_size, ret_bits](int tt, int tid){
            // Send shares of the sub-LUTs
            tool->fast_OT<TO,uint8_t>(tt, tid, spec, nullptr, nullptr, subLUT_size, 8,
                ret_bits);});
        tool->set_task(1, 0, [tool, &z_first8bits, &z_carry, z_size](int tt, int tid){
            // Receive shares of the input carries after the 8th bit
            tool->fast_OT<uint8_t,uint8_t>(tt, tid, nullptr, z_first8bits.data(),
                z_carry.data(), z_size, 8, z_bits - 8);});
        tool->run_tasks();

        for (int i = 0; i < z_size; i++) delete[] spec[i];
        delete[] spec;
    } else {
        // Generate random shares for this party's carries
        emp::PRG prg;
        prg.random_data(z_carry.data(), z_size * sizeof(uint8_t));
        // Compute shares for the other party's carries
        uint8_t **z_carry_spec;
        z_carry_spec = new uint8_t *[z_size];
        for (int i = 0; i < z_size; i++) {
            z_carry_spec[i] = new uint8_t[n_spec];
            z_carry[i] &= carry_mask;
            for (uint64_t j = 0; j < n_spec; j++) {
                uint64_t ind_carry = (((uint64_t(z[i]) & bit8_mask) + j) >> 8) & uint64_t(1);
                z_carry_spec[i][j] = (ind_carry - z_carry[i]) & carry_mask;
            }
        }
        // The same input must be used for each entry of the sub-LUT, so we must repeat z.
        vector<uint8_t> z_repeated(subLUT_size);
        for (int i = 0; i < z_size; i++) for (int k = 0; k < n_subLUT; k++)
            z_repeated[i*n_subLUT+k] = z[i] & bit8_mask;

        // We set two parallel OTs of different size.
        tool->setup_rOT_threads(subLUT_size, 8);
        tool->setup_rOT_threads(z_size, 0, 0, 0, 8);
        tool->set_task(0, 0, [tool, &z_repeated, &large_LUT_ret, subLUT_size, ret_bits
        ](int tt, int tid){
            // Receive shares of the sub-LUTs
            tool->fast_OT<TO,uint8_t>(tt, tid, nullptr, z_repeated.data(),
                large_LUT_ret.data(), subLUT_size, 8, ret_bits);});
        tool->set_task(1, 0, [tool, &z_carry_spec, z_size](int tt, int tid){
            // Send shares of the input carries after the 8th bit
            tool->fast_OT<uint8_t,uint8_t>(tt, tid, z_carry_spec, nullptr, nullptr, z_size, 8,
                z_bits - 8);});
        tool->run_tasks();

        for (int i = 0; i < z_size; i++) delete[] z_carry_spec[i];
        delete[] z_carry_spec;
    }

    // Form sub-LUTs from the large LUT output
    vector<vector<TO>> subLUTs(n_subLUT);
    for (int k = 0; k < n_subLUT; k++) subLUTs[k] = vector<TO>(z_size);
    for (int i = 0; i < z_size; i++) for (int k = 0; k < n_subLUT; k++)
        subLUTs[k][i] = large_LUT_ret[i*n_subLUT+k];

    // Get additive shares of the last input bits of z (the "tail") by adding the carry of the
    // first 8 bits.
    vector<uint8_t> z_tail(z_size);
    for (int i = 0; i < z_size; i++) z_tail[i] = ((z[i] >> 8) + z_carry[i]) & carry_mask;

    if (do_filter) {
        // Filter the sub-LUTs to get the correct output
        tool->setup_rOT_threads(z_size, z_bits-8, 0, 0, z_bits-8);
        std::vector<std::vector<TO>> ret = {bit_filter(tool, 0, subLUTs, z_tail.data(),
            z_size, z_bits-8, ret_bits, false, xor_bits, add1_bits)};
        return std::make_pair(std::move(ret), vector<uint8_t>());
    } else {
        // Return subLUTs and the tail of z.
        return std::make_pair(std::move(subLUTs), std::move(z_tail));
    }
}


template<typename TO, typename TX, typename TY, bool do_square>
std::vector<TO> mantissa_mul(NSCtool *tool, int tid, const TX *x, const TY *y, int sz,
    uint8_t field_bits, uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1,
    bool setup_rOT) {
    // WARN: This function uses 'fp_op_dir[tid]' and possibly 'fp_op_rev[tid]'.
    // Perform integer multiplication on the field GF[2^field_bits].
    if (x_bits == 0) x_bits = field_bits;
    if (y_bits == 0) y_bits = field_bits;
    if (do_square) y_bits = x_bits;
    assert(x_bits <= y_bits);
    bool compute_x_carries = (x_bits < field_bits - do_square);
    bool compute_y_carries = (!do_square && y_bits < field_bits);
    bool compute_carries = (compute_x_carries || compute_y_carries);
    bool compute_carry_product = (compute_x_carries && (compute_y_carries || do_square) &&
        x_bits + y_bits < field_bits);
    assert(0 <= tid && tid < 3);
    assert(x_bits <= field_bits && y_bits <= field_bits);
    assert(x_bits <= 8*sizeof(TX) && y_bits <= 8*sizeof(TY));
    assert(1 < field_bits && field_bits <= 8*sizeof(TO));

    // Compute size of cross terms used in Gilboa's protocol. Recall that if we are computing
    // a square then we only need to compute one of the two cross terms.
    uint8_t jmax = do_square ? std::min(x_bits, uint8_t(field_bits - 1)) : x_bits;
    int x_blocks = jmax*sz;
    if (setup_rOT) {
        // In this case we only setup the rOT batches. The multiplication itself is not
        // performed in this call of the function, but a later one.
        uint8_t tid_onehot[3] = {0, 0, 0};
        tid_onehot[tid] = 1;
        uint64_t dir_rOTs = x_blocks + compute_x_carries*sz + compute_y_carries*sz +
            compute_carry_product*sz;
        uint64_t rev_rOTs = (!do_square)*x_blocks + compute_x_carries*sz +
            compute_y_carries*sz + compute_carry_product*sz;
        if (dir_rOTs > 0)
            tool->setup_rOT_threads(dir_rOTs, tid_onehot[0], tid_onehot[1], tid_onehot[2]);
        if (rev_rOTs > 0)
            tool->setup_rOT_threads(rev_rOTs, 0, 0, 0,
                tid_onehot[0], tid_onehot[1], tid_onehot[2]);
        // Reserve rOTs for the manager thread (tt==2)
        uint64_t manager_rOTs = compute_x_carries*sz + compute_y_carries*sz;
        if (manager_rOTs > 0) {
            if (tool->is_sender[2][tid]) {
                tool->fill_rOT_send_buffer_unsafe(2, tid, manager_rOTs, 1);
            } else {
                tool->fill_rOT_recv_buffer_unsafe(2, tid, manager_rOTs, 1);
            }
        }
        return {};
    }

    // Compute masks that will be used
    TX x_mask = (x_bits == sizeof(TX)) ? -TX(1) : ((TX(1) << x_bits) - 1);
    TY y_mask = (y_bits == sizeof(TY)) ? -TY(1) : ((TY(1) << y_bits) - 1);
    TO ret_mask = (field_bits == sizeof(TO)) ? -TO(1) : ((TO(1) << field_bits) - 1);

    // Compute cross terms in the product of mantissas (using Gilboa's protocol).
    // If we are computing a square, only one of the two cross terms is needed.
    std::vector<TO> cross_term_blocks;
    std::vector<uint8_t> cross_term_choices;
    std::vector<int32_t> block_n_bits(x_blocks);
    for (int i = 0; i < x_blocks; i+=jmax)
        for (uint8_t j = 0; j < jmax; j++)
            block_n_bits[i+j] = (field_bits - do_square) - j;
    std::vector<std::vector<TO>> cross_terms(2);
    std::function<void(int,int)> tasks[3];
    using TB1 = std::conditional_t<do_square,TX,TY>;
    const TB1 *block1_vec;
    TB1 block1_mask;
    if constexpr(do_square) {
        block1_vec = x;
        block1_mask = x_mask;
    } else {
        block1_vec = y;
        block1_mask = y_mask;
    }
    int c;

    if (!do_square || tool->party == nsc::ALICE) {
        cross_term_blocks = std::vector<TO>(x_blocks);
        c = 0;
        for (int i = 0; i < x_blocks; i+=jmax) {
            for (uint8_t j = 0; j < jmax; j++) cross_term_blocks[i+j] =
                block1_vec[c] & block1_mask;
            c++;
        }
        // Use multiple 1-2 OT to compute digit by digit multiplication
        int tn = (tool->party == nsc::ALICE) ? 0 : 1;
        tasks[tn] = [tool, tn, &cross_term_blocks, x_blocks, field_bits, &cross_terms,
        &block_n_bits](int tt, int tid){
            cross_terms[tn] = tool->do_COT<TO>(tt, tid, &cross_term_blocks, nullptr, x_blocks,
                field_bits
                , true, block_n_bits.data() // variable bitwidth filtering
                );};
    }

    if (!do_square || tool->party == nsc::BOB) {
        cross_term_choices = std::vector<uint8_t>(x_blocks);
        TX block1_choice_term;
        c = 0;
        for (int i = 0; i < x_blocks; i+=jmax) {
            block1_choice_term = x[c];
            for (uint8_t j = 0; j < jmax; j++) {
                cross_term_choices[i+j] = block1_choice_term & 1;
                block1_choice_term >>= 1;
            }
            c++;
        }
        // Use multiple 1-2 OT to compute digit by digit multiplication
        int tn = (tool->party == nsc::BOB) ? 0 : 1;
        tasks[tn] = [tool, tn, &cross_term_choices, x_blocks, field_bits, &cross_terms,
        &block_n_bits](int tt, int tid){
            cross_terms[tn] = tool->do_COT<TO>(tt, tid, nullptr, cross_term_choices.data(),
                x_blocks, field_bits
                , true, block_n_bits.data() // variable bitwidth filtering
                );};
    }

    uint8_t carry_bits = compute_carry_product ? (field_bits - x_bits - y_bits) : 1;
    std::vector<uint8_t> last_bits, carries_1bit;
    std::vector<TO> neg_carries;
    if (compute_carries) {
        int n_carries = compute_x_carries*sz + compute_y_carries*sz;
        last_bits = std::vector<uint8_t>(n_carries);
        c = 0;
        if (compute_x_carries) for (int i = 0; i < sz; i++) {
            last_bits[c] = (x[i] >> (x_bits - 1));
            c++;
        }
        if (compute_y_carries) for (int i = 0; i < sz; i++) {
            last_bits[c] = (y[i] >> (y_bits - 1));
            c++;
        }
        tasks[2] = [tool, xlb_is_1, ylb_is_1, n_carries, compute_y_carries, sz, carry_bits,
        &last_bits, &neg_carries, &carries_1bit](int tt, int tid){
            // TODO: implement different bitwidths for each of the two LUTs
            neg_carries = LUT_private_fun(tool, tt, tid,
                tool->tables.carry_ext_tables[xlb_is_1], last_bits.data(), n_carries, 1,
                carry_bits, 0, false, true, 0, &(tool->tables.carry_ext_tables[ylb_is_1]),
                compute_y_carries*sz);
            carries_1bit = std::vector<uint8_t>(n_carries);
            // Positive and negative carries are equal mod 2.
            for (int i = 0; i < n_carries; i++) carries_1bit[i] = neg_carries[i] & 1;
        };
    }

    // Run tasks
    tool->set_task(0, tid, std::move(tasks[0]));
    if (!do_square) tool->set_task(1, tid, std::move(tasks[1]));
    tool->th_scheduled[0][tid].notify_all();
    if (!do_square) tool->th_scheduled[1][tid].notify_all();
    if (compute_carries) tasks[2](2, tid);
    tool->wait_task(0, tid);
    if (!do_square) tool->wait_task(1, tid);

    // Compute carry terms if needed
    std::vector<TO> carry_terms;
    std::vector<std::vector<TO>> carry_term_choices;
    std::vector<int32_t> carry_terms_n_bits;
    std::vector<uint8_t> choice_vector;
    if (compute_carries) {
        int n_carry_terms = compute_x_carries*sz + compute_y_carries*sz +
            compute_carry_product*sz;
        carry_term_choices = {std::vector<TO>(n_carry_terms, 0),
            std::vector<TO>(n_carry_terms)};
        carry_terms_n_bits = std::vector<int32_t>(n_carry_terms);
        choice_vector = std::vector<uint8_t>(n_carry_terms);
        int32_t x_carry_term_bits = 0, y_carry_term_bits = 0;
        c = 0;
        if (compute_x_carries) {
            memcpy(&(choice_vector[c]), &(carries_1bit[0]), sz * sizeof(uint8_t));
            x_carry_term_bits = field_bits - x_bits - do_square;
            for (int i = 0; i < sz; i++) {
                carry_term_choices[1][c] = block1_vec[i] & block1_mask; // convert from TI to TO
                carry_terms_n_bits[c] = x_carry_term_bits;
                c++;
            }
        }
        if (compute_y_carries) {
            memcpy(&(choice_vector[c]), &(carries_1bit[c]), sz * sizeof(uint8_t));
            y_carry_term_bits = field_bits - y_bits;
            for (int i = 0; i < sz; i++) {
                carry_term_choices[1][c] = x[i] & x_mask; // convert from TI to TO
                carry_terms_n_bits[c] = y_carry_term_bits;
                c++;
            }
        }
        if (compute_carry_product) {
            // x's carry is the selection bit; y's carry is the message (or x's carry again if
            // we're computing a square)
            // WARN: the carry product computed here is negative
            memcpy(&(choice_vector[c]), &(carries_1bit[0]), sz * sizeof(uint8_t));
            int offset = compute_y_carries ? sz : 0;
            memcpy(&(carry_term_choices[1][c]), &(neg_carries[offset]), sz * sizeof(TO));
            for (int i = 0; i < sz; i++) {
                // TODO: change type of bitwidth vectors to uint8_t and (maybe) use memset
                carry_terms_n_bits[c] = carry_bits;
                c++;
            }
        }
        // Note that x_carry_term_bits >= carry_bits and y_carry_term_bits >= carry_bits
        int32_t carry_term_max_bits = std::max(x_carry_term_bits, y_carry_term_bits);
        // TODO: Implement cheaper 1-out-of-2 filter
        carry_terms = bit_filter(tool, tid, carry_term_choices, choice_vector.data(),
            n_carry_terms, 1, carry_term_max_bits, false, 0, 0
            , true, carry_terms_n_bits.data() // variable bitwidth filtering
            );
    }

    // Compute the product of mantissas
    std::vector<TO> ret(sz);
    c = 0;
    if (do_square) {
        for (int i = 0; i < sz; i++) {
            ret[i] = TO(x[i] & x_mask);
            ret[i] *= ret[i];
            for (uint8_t j = 0; j < jmax; j++) {
                ret[i] += (cross_terms[0][c] << (j + 1));
                c++;
            }
        }
        c = 0;
        if (compute_x_carries) for (int i = 0; i < sz; i++) {
            ret[i] -= (carry_terms[c] << (x_bits + 1));
            c++;
        }
        if (compute_carry_product) for (int i = 0; i < sz; i++) {
            ret[i] -= (carry_terms[c] << (2*x_bits));
            c++;
        }
    } else {
        for (int i = 0; i < sz; i++) {
            ret[i] = TO(x[i] & x_mask) * TO(y[i] & y_mask);
            for (uint8_t j = 0; j < jmax; j++) {
                ret[i] += (cross_terms[0][c] << j);
                c++;
            }
        }
        c = 0;
        for (int i = 0; i < sz; i++) for (uint8_t j = 0; j < jmax; j++) {
            ret[i] += (cross_terms[1][c] << j);
            c++;
        }
        c = 0;
        if (compute_x_carries) for (int i = 0; i < sz; i++) {
            ret[i] -= (carry_terms[c] << x_bits);
            c++;
        }
        if (compute_y_carries) for (int i = 0; i < sz; i++) {
            ret[i] -= (carry_terms[c] << y_bits);
            c++;
        }
        if (compute_carry_product) for (int i = 0; i < sz; i++) {
            ret[i] -= (carry_terms[c] << (x_bits + y_bits));
            c++;
        }
    }
    for (int i = 0; i < sz; i++) ret[i] &= ret_mask;

    return ret;
}


template<bool do_square>
void setup_rOT_mul(NSCtool *tool, int tid, int sz, uint8_t field_bits, uint8_t x_bits,
    uint8_t y_bits) {
    mantissa_mul<uint64_t,uint64_t,uint64_t,do_square>(tool, tid, nullptr, nullptr, sz,
        field_bits, x_bits, true, y_bits, true, true);
}


template <typename T>
std::vector<T> bit_half_filter(NSCtool *tool, int tt, int tid,
    const std::vector<std::vector<T> const *> *spec_vec_ptr,
    uint8_t *x, int x_size, uint8_t x_bits, uint8_t ret_bits, bool xor_in, uint8_t xor_bits,
    uint8_t add1_bits, bool variable_bitwidth, const int32_t *bw_y_arr) {
    // Similar to a filter, but the sender owns the messages (or equivalently, the receiver's
    // share of the INPUT messages is always zero). Optionally, the selection bits may be
    // entirely owned by the receiver, in which case the function becomes an OT with secret
    // sharing of the chosen message. If 'variable_bitwidth' is true then the input must
    // cannot be a concatenation of shares.
    assert(tt == 0 || tt == 1);
    assert(x_bits <= 8);
    assert(ret_bits <= 8*sizeof(T) && 8*sizeof(T) <= 64);
    assert(xor_bits + add1_bits <= ret_bits);
    assert(!variable_bitwidth || ((xor_bits == 0 || xor_bits == ret_bits) &&
        (add1_bits == 0 || add1_bits == ret_bits)));
    uint8_t add2_bits = ret_bits - xor_bits - add1_bits;
    T x_mask = (x_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << x_bits) - T(1));
    T xor_mask = (xor_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << xor_bits) - T(1));
    T add1_mask = (add1_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << add1_bits) - T(1));
    uint64_t add2_mask = (add2_bits == 8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1) << add2_bits) - uint64_t(1));
    uint64_t ret_mask = (ret_bits == 8*sizeof(uint64_t)) ? -uint64_t(1) :
        ((uint64_t(1) << ret_bits) - uint64_t(1));

    std::vector<T> ret(x_size);
    if (tool->is_sender[tt][tid]) { // local party is the sender
        assert(spec_vec_ptr != nullptr);
        int n_spec = spec_vec_ptr->size();
        int n_choices = (1 << x_bits);
        assert(n_spec <= n_choices);
        for (int i = 0; i < n_spec; i++) {
            assert((*spec_vec_ptr)[i]->size() >= x_size);
        }
        vector<std::vector<T> const *> spec_pow2(n_choices);
        for (int i = 0; i < n_spec; i++) {
            spec_pow2[i] = (*spec_vec_ptr)[i];
        }
        std::vector<T> unused_vec;
        if (n_choices > n_spec) {
            unused_vec = std::vector<T>(x_size, 0);
            for (int i = n_spec; i < n_choices; i++) {
                spec_pow2[i] = &unused_vec; // unused entries
            }
        }

        T **spec;
        spec = new T *[x_size];
        // WARN: for share generation we must consider all 2^x_bits possible input choices,
        // even if we're filtering less than 2^x_bits elements.
        // TODO: Modify the 'get_LUT_shares' function so that it doesn't need to consider all
        // 2^x_bits possible input choices in cases when we're filtering less than 2^x_bits
        // elements.
        // TODO: compute masks inside function instead of providing them as input.
        get_LUT_shares<1>(spec_pow2, x, spec, ret.data(), x_size, n_choices, x_bits,
            xor_bits, add1_bits, add2_mask, ret_mask, xor_in);
        tool->fast_OT<T,uint8_t>(tt, tid, spec, nullptr, nullptr, x_size, x_bits, ret_bits,
            variable_bitwidth, bw_y_arr);

        for (int i = 0; i < x_size; i++)
            delete[] spec[i];
        delete[] spec;
    } else { // local party is the receiver
        assert(x != nullptr);
        tool->fast_OT<T,uint8_t>(tt, tid, nullptr, x, ret.data(), x_size, x_bits, ret_bits,
            variable_bitwidth, bw_y_arr);
    }

    return ret;
}


// TODO: use multiplication for filtering whenever possible
template <typename T>
std::vector<T> bit_filter(NSCtool *tool, int tid,
    const std::vector<std::vector<T> const *> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits, uint8_t ret_bits, bool xor_in, uint8_t xor_bits,
    uint8_t add1_bits, bool variable_bitwidth, const int32_t *bw_y_arr) {
    int n_spec = spec_vec.size();
    int n_choices = (1 << x_bits);
    assert(n_spec <= n_choices);
    assert(x_bits <= 8);
    for (int i = 0; i < n_spec; i++) assert(spec_vec[i]->size() >= x_size);
    assert(ret_bits <= 8*sizeof(T) && 8*sizeof(T) <= 64);
    assert(xor_bits + add1_bits <= ret_bits);
    uint8_t add2_bits = ret_bits - xor_bits - add1_bits;
    std::vector<T> ret;

    // Use COT if possible
    bool use_COT = (x_bits == 1) && (xor_bits == 0) && (add1_bits == 0 || add2_bits == 0);
    if (use_COT) {
        ret = std::vector<T>(x_size);
        std::vector<T> delta(x_size);
        T ret_mask = (ret_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << ret_bits) - T(1));
        for (int i = 0; i < x_size; i++) {
            bool x_i = x[i] & 1;
            T y_i = (*(spec_vec[1]))[i] - (*(spec_vec[0]))[i];
            ret[i] = (*(spec_vec[0]))[i];
            ret[i] += x_i ? y_i : 0;
            delta[i] = (x_i ? -y_i : y_i) & ret_mask;
        }
        int party = tool->party;
        std::vector<T> prod_1, prod_2;
        tool->set_task(party-1, tid, [tool, &delta, x_size, ret_bits, variable_bitwidth,
        bw_y_arr, &prod_1](int tt, int tid){
            prod_1 = tool->do_COT<T>(tt, tid, &delta, nullptr, x_size, ret_bits
                , variable_bitwidth, bw_y_arr // variable bitwidth filtering
                );});
        uint8_t *x_bool_ptr = x;
        #ifdef SECFLOAT_OT_PACK__
            std::vector<uint8_t> x_bool(x_size);
            for (int i = 0; i < x_size; i++) x_bool[i] = x[i] & 1;
            x_bool_ptr = x_bool.data();
        #endif
        tool->set_task((3-party)-1, tid, [tool, x_bool_ptr, x_size, ret_bits, variable_bitwidth,
        bw_y_arr, &prod_2](int tt, int tid){
            prod_2 = tool->do_COT<T>(tt, tid, nullptr, x_bool_ptr, x_size, ret_bits
                , variable_bitwidth, bw_y_arr // variable bitwidth filtering
                );});
        tool->th_scheduled[0][tid].notify_all(); tool->th_scheduled[1][tid].notify_all();
        tool->wait_task(0, tid); tool->wait_task(1, tid);
        for (int i = 0; i < x_size; i++) {
            ret[i] += prod_1[i] + prod_2[i];
            ret[i] &= ret_mask;
        }
        return ret;
    }

    std::vector<T> recv_array;

    tool->set_task(0, tid, [tool, &spec_vec, &x, x_size, x_bits, ret_bits, xor_in, xor_bits,
    add1_bits, variable_bitwidth, bw_y_arr, &ret](int tt, int tid){
        ret = bit_half_filter(tool, tt, tid, &spec_vec, x, x_size, x_bits, ret_bits, xor_in,
            xor_bits, add1_bits, variable_bitwidth, bw_y_arr);});
    tool->set_task(1, tid, [tool, &spec_vec, &x, x_size, x_bits, ret_bits, xor_in, xor_bits,
    add1_bits, variable_bitwidth, bw_y_arr, &recv_array](int tt, int tid){
        recv_array = bit_half_filter(tool, tt, tid, &spec_vec, x, x_size, x_bits, ret_bits,
            xor_in, xor_bits, add1_bits, variable_bitwidth, bw_y_arr);});
    tool->th_scheduled[0][tid].notify_all(); tool->th_scheduled[1][tid].notify_all();
    tool->wait_task(0, tid); tool->wait_task(1, tid);

    T xor_mask = (xor_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << xor_bits) - T(1));
    T add1_mask = (add1_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << add1_bits) - T(1));
    T add2_mask = (add2_bits == 8*sizeof(T)) ? -T(1) : ((T(1) << add2_bits) - T(1));
    for (int i = 0; i < x_size; i++) {
        T ret_data = ret[i];
        T recv_data = recv_array[i];
        ret[i] = (ret_data ^ recv_data) & xor_mask;
        ret_data >>= xor_bits;
        recv_data >>= xor_bits;
        ret[i] |= (((ret_data + recv_data) & add1_mask) << xor_bits);
        ret_data >>= add1_bits;
        recv_data >>= add1_bits;
        ret[i] |= (((ret_data + recv_data) & add2_mask) << (xor_bits + add1_bits));
    }

    return ret;
}


template <typename T>
std::vector<T> bit_filter(NSCtool *tool, int tid,
    const std::vector<std::vector<T>> &spec_vec, uint8_t* x, int x_size, uint8_t x_bits,
    uint8_t ret_bits, bool xor_in, uint8_t xor_bits, uint8_t add1_bits, bool variable_bitwidth,
    const int32_t *bw_y_arr) {
    int n_spec = spec_vec.size();
    std::vector<std::vector<T> const *> spec_pointer(n_spec);
    for (int i = 0; i < n_spec; i++) spec_pointer[i] = &(spec_vec[i]);
    return bit_filter(tool, tid, spec_pointer, x, x_size, x_bits, ret_bits, xor_in, xor_bits,
        add1_bits, variable_bitwidth, bw_y_arr);
}


F32Array filter(NSCtool *tool, int tid, const std::vector<F32Array const *> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits) {
    //WARN: Filter input must be XOR-shared!!! (think of parallel logical flags)
    int n_spec = spec_vec.size();
    int n_choices = (1 << x_bits);
    assert(n_spec <= n_choices);
    assert(x_bits <= 8);
    for (int i = 0; i < n_spec; i++) assert(spec_vec[i]->size >= x_size);
    vector<F32Array const *> spec_pow2(n_choices);
    for (int i = 0; i < n_spec; i++) spec_pow2[i] = spec_vec[i];
    // Initialize unused entries
    const F32Array empty_array = F32Array(x_size);
    for (int i = n_spec; i < n_choices; i++)
        spec_pow2[i] = &empty_array;

    int m_bits = 24, e_bits = 9;
    int ret_bits = m_bits + e_bits + 1 + 3; // = 37
    uint64_t x_mask = (uint64_t(1) << x_bits) - 1;
    uint64_t m_mask = (uint64_t(1) << m_bits) - 1; // 'F32Array' uses 24 bits for mantissa
    uint64_t e_mask = (uint64_t(1) << e_bits) - 1; // 'F32Array' uses 9 bits for exp.
    uint64_t ret_mask = (uint64_t(1) << ret_bits) - 1; // 37 bits for all data in 'F32Array'

    uint64_t *ret_int64 = new uint64_t[x_size];
    uint64_t *recv_int64 = new uint64_t[x_size];
    uint64_t **spec = new uint64_t *[x_size];
    emp::PRG prg;
    prg.random_data(ret_int64, x_size * sizeof(uint64_t));
    const F32Array* spec_data;
    uint64_t jmax = spec_pow2.size();
    for (int i = 0; i < x_size; i++) {
        spec[i] = new uint64_t[jmax];
        ret_int64[i] &= ret_mask;
        for (uint64_t j = 0; j < jmax; j++) {
            uint64_t idx = (((uint64_t)x[i]) ^ j) & x_mask; // XOR-shared
            spec_data = spec_pow2[idx];
            uint64_t ret_data = ret_int64[i];
            uint64_t spec_data_m = spec_data->m[i] & m_mask;
            uint64_t ret_data_m = ret_data & m_mask;
            ret_data >>= m_bits;
            uint64_t spec_data_e = spec_data->e[i] & e_mask;
            uint64_t ret_data_e = ret_data & e_mask;
            ret_data >>= e_bits;
            uint64_t spec_data_s = spec_data->s[i] & 1;
            uint64_t ret_data_s = ret_data & 1;
            ret_data >>= 1;
            uint64_t spec_data_zb = spec_data->zb[i] & 1;
            uint64_t ret_data_zb = ret_data & 1;
            ret_data >>= 1;
            uint64_t spec_data_ib = spec_data->ib[i] & 1;
            uint64_t ret_data_ib = ret_data & 1;
            ret_data >>= 1;
            uint64_t spec_data_nb = spec_data->nb[i] & 1;
            uint64_t ret_data_nb = ret_data & 1;
            spec[i][j] =
                (((spec_data_nb - ret_data_nb) & 1) << (m_bits + e_bits + 3)) |
                (((spec_data_ib - ret_data_ib) & 1) << (m_bits + e_bits + 2)) |
                (((spec_data_zb - ret_data_zb) & 1) << (m_bits + e_bits + 1)) |
                (((spec_data_s - ret_data_s) & 1) << (m_bits + e_bits)) |
                (((spec_data_e - ret_data_e) & e_mask) << m_bits) |
                ((spec_data_m - ret_data_m) & m_mask);
        }
    }

    if (tool->party == nsc::ALICE) {
        tool->set_task(0, tid, [tool, &spec, x_size, x_bits, ret_bits](int tt, int tid){
            tool->fast_OT<uint64_t,uint8_t>(tt, tid, spec, nullptr, nullptr, x_size,
                x_bits, ret_bits);});
        tool->set_task(1, tid, [tool, &x, &recv_int64, x_size, x_bits, ret_bits
        ](int tt, int tid){
            tool->fast_OT<uint64_t,uint8_t>(tt, tid, nullptr, x, recv_int64, x_size,
                x_bits, ret_bits);});
    } else { // tool->party == BOB
        tool->set_task(1, tid, [tool, &spec, x_size, x_bits, ret_bits](int tt, int tid){
            tool->fast_OT<uint64_t,uint8_t>(tt, tid, spec, nullptr, nullptr, x_size,
                x_bits, ret_bits);});
        tool->set_task(0, tid, [tool, &x, &recv_int64, x_size, x_bits, ret_bits
        ](int tt, int tid){
            tool->fast_OT<uint64_t,uint8_t>(tt, tid, nullptr, x, recv_int64, x_size,
                x_bits, ret_bits);});
    }
    tool->th_scheduled[0][tid].notify_all(); tool->th_scheduled[1][tid].notify_all();
    tool->wait_task(0, tid); tool->wait_task(1, tid);

    F32Array ret = F32Array(x_size);
    for (int i = 0; i < x_size; i++) {
        uint64_t ret_data = ret_int64[i];
        uint64_t recv_data = recv_int64[i];
        ret.m[i] = (ret_data + recv_data) & m_mask;
        ret_data >>= m_bits;
        recv_data >>= m_bits;
        ret.e[i] = (ret_data + recv_data) & e_mask;
        ret_data >>= e_bits;
        recv_data >>= e_bits;
        ret.s[i] = (ret_data + recv_data) & 1;
        ret_data >>= 1;
        recv_data >>= 1;
        ret.zb[i] = (ret_data + recv_data) & 1;
        ret_data >>= 1;
        recv_data >>= 1;
        ret.ib[i] = (ret_data + recv_data) & 1;
        ret_data >>= 1;
        recv_data >>= 1;
        ret.nb[i] = (ret_data + recv_data) & 1;
    }

    for (int i = 0; i < x_size; i++)
        delete[] spec[i];
    delete[] spec;
    delete[] ret_int64;
    delete[] recv_int64;

    return ret;
}


F32Array filter(NSCtool *tool, int tid, const std::vector<F32Array> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits) {
    int n_spec = spec_vec.size();
    std::vector<F32Array const *> spec_pointer(n_spec);
    for (int i = 0; i < n_spec; i++) spec_pointer[i] = &(spec_vec[i]);
    return filter(tool, tid, spec_pointer, x, x_size, x_bits);
}


F32Array output(NSCtool *tool, int party_, const F32Array& x) {
    // WARN: If 'party_== nsc::PUBLIC' then the output shares cannot be used for secure
    // operations!!!
    // First we will check if any of the inf/nan/zero flags is on. If so, we do not reveal the
    // mantissa nor the exponent (and possibly not the sign either). To do this we make a list
    // of output choices and then we filter based on the flags.
    int sz = x.size;
    std::vector<uint8_t> flags(sz);
    for (int i = 0; i < sz; i++) {
        flags[i] = ((x.zb[i] & 1) << 2) | ((x.ib[i] & 1) << 1) | (x.nb[i] & 1);
    }
    std::vector<F32Array> x_safe_choices(8);
    for (uint8_t k = 0; k < 8; k++) {
        bool nb = k & 1;
        bool ib = (k >> 1) & 1;
        bool zb = (k >> 2) & 1;
        bool flags_off = !(nb || ib || zb);
        uint8_t nb_share = 0, ib_share = 0, zb_share = 0;
        uint32_t m_share = 0;
        if (tool->party == PUBLIC_PROVIDER) {
            nb_share = nb;
            ib_share = ib;
            zb_share = zb;
            m_share = (1 << 23);
        }
        x_safe_choices[k] = F32Array(sz);
        for (int i = 0; i < sz; i++) {
            // If a flag is on, lower priority flags are not revealed
            x_safe_choices[k].nb[i] = nb_share;
            x_safe_choices[k].ib[i] = nb ? 0 : ib_share;
            x_safe_choices[k].zb[i] = (nb || ib) ? 0 : zb_share;
            // The sign must be revealed is the number is Inf or all flags are off, but not if
            // the number is NaN or zero
            x_safe_choices[k].s[i] = (nb || (!ib && zb)) ? 0 : x.s[i];
            // Mantissa and exponent are only revealed if all flags are off
            x_safe_choices[k].m[i] = flags_off ? x.m[i] : m_share;
            x_safe_choices[k].e[i] = flags_off ? x.e[i] : 0;
        }
    }

    // Filter the correct output, reveal it and return it
    tool->setup_rOT_threads(sz, 3, 0, 0, 3, 0, 0);
    F32Array x_safe = filter(tool, 0, x_safe_choices, flags.data(), sz, 3);
    return std::move(output_unsafe(tool, party_, x_safe));
}


// To avoid linkage failure
template std::vector<uint64_t> mantissa_mul<uint64_t,uint64_t,uint64_t,true>(
    NSCtool *tool, int tid, const uint64_t *x, const uint64_t *y, int sz, uint8_t field_bits,
    uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1, bool setup_rOT);
template std::vector<uint64_t> mantissa_mul<uint64_t,uint32_t,uint32_t,false>(
    NSCtool *tool, int tid, const uint32_t *x, const uint32_t *y, int sz, uint8_t field_bits,
    uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1, bool setup_rOT);
template std::vector<uint64_t> mantissa_mul<uint64_t,uint32_t,uint32_t,true>(
    NSCtool *tool, int tid, const uint32_t *x, const uint32_t *y, int sz, uint8_t field_bits,
    uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1, bool setup_rOT);
template std::vector<uint64_t> mantissa_mul<uint64_t,uint64_t,uint32_t,false>(
    NSCtool *tool, int tid, const uint64_t *x, const uint32_t *y, int sz, uint8_t field_bits,
    uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1, bool setup_rOT);
template std::vector<uint64_t> mantissa_mul<uint64_t,uint32_t,uint64_t,false>(
    NSCtool *tool, int tid, const uint32_t *x, const uint64_t *y, int sz, uint8_t field_bits,
    uint8_t x_bits, bool xlb_is_1, uint8_t y_bits, bool ylb_is_1, bool setup_rOT);
template void setup_rOT_mul<false>(NSCtool *tool, int tid, int sz, uint8_t field_bits,
    uint8_t x_bits, uint8_t y_bits);
template void setup_rOT_mul<true>(NSCtool *tool, int tid, int sz, uint8_t field_bits,
    uint8_t x_bits, uint8_t y_bits);
template std::vector<uint8_t> bit_filter(NSCtool *tool, int tid,
    const std::vector<std::vector<uint8_t>> &spec_vec, uint8_t* x, int x_size, uint8_t x_bits,
    uint8_t ret_bits, bool xor_in, uint8_t xor_bits, uint8_t add1_bits, bool variable_bitwidth,
    const int32_t *bw_y_arr);
template std::vector<uint64_t> bit_filter(NSCtool *tool, int tid,
    const std::vector<std::vector<uint64_t>> &spec_vec, uint8_t* x, int x_size, uint8_t x_bits,
    uint8_t ret_bits, bool xor_in, uint8_t xor_bits, uint8_t add1_bits, bool variable_bitwidth,
    const int32_t *bw_y_arr);
template std::vector<uint8_t> LUT_private_fun(NSCtool *tool, int tt, int tid,
    const std::vector<uint8_t> &spec_vec, uint8_t* z, int z_size, uint8_t z_bits,
    uint8_t ret_bits, uint8_t xor_bits, bool xor_in, bool carry_bit, uint8_t add1_bits,
    const std::vector<uint8_t> *spec_vec_2, int spec_2_size);
template std::vector<uint64_t> LUT_private_fun(NSCtool *tool, int tt, int tid,
    const std::vector<uint64_t> &spec_vec, uint8_t* z, int z_size, uint8_t z_bits,
    uint8_t ret_bits, uint8_t xor_bits, bool xor_in, bool carry_bit, uint8_t add1_bits,
    const std::vector<uint64_t> *spec_vec_2, int spec_2_size);
template std::vector<uint64_t> LUT_private_fun(NSCtool *tool, int tt, int tid,
    const std::vector<uint64_t> &spec_vec, uint64_t* z, int z_size, uint8_t z_bits,
    uint8_t ret_bits, uint8_t xor_bits, bool xor_in, bool carry_bit, uint8_t add1_bits,
    const std::vector<uint64_t> *spec_vec_2, int spec_2_size);
template std::pair<std::vector<std::vector<uint64_t>>, std::vector<uint8_t>> LUT_large_fun<9>(
    NSCtool *tool, const std::vector<uint64_t> &spec_vec, uint64_t* z, int z_size,
    uint8_t ret_bits, uint8_t xor_bits = 0, uint8_t add1_bits, bool do_filter);

} // namespace nsc