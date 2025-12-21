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

#include "nsc-reveal.h"
#include <cstdint>
#include <cstdio>

// #define NSC_REVEAL_IND 0

using namespace nsc;

template <typename T>
void reveal(NSCtool *tool, int party_, T* x, int x_bits, int xor_bits) {
    #ifdef NSC_REVEAL_IND
        assert(xor_bits <= x_bits);
        IOPack *fp_op_dir = tool->iopack[0][0];
        T* ret = new T[NSC_REVEAL_IND+1];
        tool->set_task(0, 0, [tool, fp_op_dir, party_, &x, &ret](int tt, int tid){
            if (party_ != nsc::BOB) {
                if (tool->party == nsc::ALICE) {
                    fp_op_dir->recv_data(ret, sizeof(T) * (NSC_REVEAL_IND+1));
                } else { // tool->party == sci::BOB
                    fp_op_dir->send_data(x, sizeof(T) * (NSC_REVEAL_IND+1));
                }
            };});
        tool->set_task(0, 1, [tool, fp_op_dir, party_, &x, &ret](int tt, int tid){
            if (party_ != nsc::ALICE) {
                if (tool->party == nsc::ALICE) {
                    fp_op_dir->send_data(x, sizeof(T) * (NSC_REVEAL_IND+1));
                } else { // tool->party == sci::BOB
                    fp_op_dir->recv_data(ret, sizeof(T) * (NSC_REVEAL_IND+1));
                }
            };});
        tool->run_tasks();
        if (tool->party == party_) {
            uint64_t xor_mask = (xor_bits == 64) ? -uint64_t(1) : (uint64_t(1) << xor_bits) - 1;
            uint64_t xor_part = (ret[NSC_REVEAL_IND] ^ x[NSC_REVEAL_IND]) & xor_mask;
            uint64_t add_bits = x_bits - xor_bits;
            uint64_t add_mask = (add_bits == 64) ? -uint64_t(1) : (uint64_t(1) << add_bits) - 1;
            uint64_t add_part = ((ret[NSC_REVEAL_IND] >> xor_bits) + (x[NSC_REVEAL_IND] >> xor_bits)
                ) & add_mask;
            T ret_pub = (add_part << xor_bits) | xor_part;
            uint64_t ret_mask = (x_bits == 64) ? -uint64_t(1) : (uint64_t(1) << x_bits) - 1;
            ret_pub &= ret_mask;
            fflush(stdout);
            printf("[%d] out  = %64llb\n", tool->party, ret_pub);
            fflush(stdout);
        }
        delete[] ret;
    #endif
}


void reveal(NSCtool *tool, int party_, const F32Array& x) {
    #ifdef NSC_REVEAL_IND
        F32Array ret = output_unsafe(tool, party_, x);
        if (tool->party == party_) {
            fflush(stdout);
            printf("[%d] sign = %64llb\n", tool->party, ret.s[NSC_REVEAL_IND]);
            printf("[%d] exp. = %64llb\n", tool->party, ret.e[NSC_REVEAL_IND]);
            printf("[%d] man. = %64llb\n", tool->party, ret.m[NSC_REVEAL_IND]);
            fflush(stdout);
        }
    #endif
}

// To avoid linkage failure
template void reveal(NSCtool *tool, int party_, uint8_t* x, int x_bits, int xor_bits);
template void reveal(NSCtool *tool, int party_, uint16_t* x, int x_bits, int xor_bits);
template void reveal(NSCtool *tool, int party_, uint32_t* x, int x_bits, int xor_bits);
template void reveal(NSCtool *tool, int party_, uint64_t* x, int x_bits, int xor_bits);