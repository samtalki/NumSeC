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

#ifndef NSC_CORE__
#define NSC_CORE__

#include "nsc-tool.h"
#include <limits>
#include <cstdint>

// We require IEE574 standard for floats!
static_assert(std::numeric_limits<float>::is_iec559);
// We require 'float' and 'uint32_t' to have the same size and alignment
static_assert(sizeof(float) == sizeof(uint32_t));
static_assert(alignof(float) == alignof(uint32_t));
// We require unsigned types to support modulo arithmetic
static_assert(std::numeric_limits<uint8_t>::is_modulo);
static_assert(std::numeric_limits<uint16_t>::is_modulo);
static_assert(std::numeric_limits<uint32_t>::is_modulo);
static_assert(std::numeric_limits<uint64_t>::is_modulo);

#define PUBLIC_PROVIDER nsc::ALICE // party in charge of providing public data

// A class to hold a secret-shared array of floating-point values
// Our class is a slight modification of the IEEE754 float32 format. We use 24 bits for the
// mantissa (one extra binary digit to the left of the fractional point). We do not support
// subnormal numbers, so the first mantissa digit is always one. This
// means that the MSB of the mantissa is identically 1. We still store this 1 as it simplifies
// the algorithm for extending the bit size of the mantissa shares. For the exponent we use 9
// bits, but the MSB is identically 0. This is only for convenience when add/subtracting
// exponents. Apart from the sign bit, we store three additional bits: a zero flag, an inf flag
// and a nan flag. If any of these three flags is on, then the MSB of the mantissa or exponent
// may take any value.
// WARN: signed zeros are not supported! this means all zeros have positive sign.
namespace nsc {
class F32Array {
public:
    int party = -1; // only used by Julia API
    bool is_locally_public = false;
    bool is_secret_share = true;
    int size = 0;          // size of array
    uint8_t *s = nullptr;  // sign
    uint8_t *nb = nullptr;  // is nan?
    uint8_t *ib = nullptr;  // is inf?
    uint8_t *zb = nullptr;  // is zero?
    uint32_t *m = nullptr; // mantissa
    uint16_t *e = nullptr; // exponent

    F32Array(){};

    // Constructor for compatibility with Julia API
    F32Array(int party_, int sz, int m_bits, int e_bits) {
        assert(party_ == nsc::ALICE || party_ == nsc::BOB || party_ == nsc::PUBLIC);
        assert(sz > 0);
        this->party = party_;
        this->is_locally_public = (party == nsc::PUBLIC);
        this->is_secret_share = true;
        this->size = sz;
        this->s = new uint8_t[sz];
        this->nb = new uint8_t[sz];
        this->ib = new uint8_t[sz];
        this->zb = new uint8_t[sz];
        this->m = new uint32_t[sz];
        this->e = new uint16_t[sz];
    }

    F32Array(int sz, bool is_locally_public_ = false, bool is_secret_share_ = true) {
        assert(sz > 0);
        this->is_locally_public = is_locally_public_;
        this->is_secret_share = is_secret_share_;
        this->size = sz;
        this->s = new uint8_t[sz];
        this->nb = new uint8_t[sz];
        this->ib = new uint8_t[sz];
        this->zb = new uint8_t[sz];
        this->m = new uint32_t[sz];
        this->e = new uint16_t[sz];
    }

    // copy constructor
    F32Array(const F32Array &other) {
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->s = new uint8_t[size];
        this->nb = new uint8_t[size];
        this->ib = new uint8_t[size];
        this->zb = new uint8_t[size];
        this->m = new uint32_t[size];
        this->e = new uint16_t[size];
        memcpy(this->s, other.s, size * sizeof(uint8_t));
        memcpy(this->nb, other.nb, size * sizeof(uint8_t));
        memcpy(this->ib, other.ib, size * sizeof(uint8_t));
        memcpy(this->zb, other.zb, size * sizeof(uint8_t));
        memcpy(this->m, other.m, size * sizeof(uint32_t));
        memcpy(this->e, other.e, size * sizeof(uint16_t));
    }

    // move constructor
    F32Array(F32Array &&other) noexcept {
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->s = other.s;
        this->nb = other.nb;
        this->ib = other.ib;
        this->zb = other.zb;
        this->m = other.m;
        this->e = other.e;
        other.s = nullptr;
        other.nb = nullptr;
        other.ib = nullptr;
        other.zb = nullptr;
        other.m = nullptr;
        other.e = nullptr;
    }

    // copy assignment
    F32Array &operator=(const F32Array &other) {
        if (this == &other) return *this;

        delete[] this->s;
        delete[] this->nb;
        delete[] this->ib;
        delete[] this->zb;
        delete[] this->m;
        delete[] this->e;
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->s = new uint8_t[size];
        this->nb = new uint8_t[size];
        this->ib = new uint8_t[size];
        this->zb = new uint8_t[size];
        this->m = new uint32_t[size];
        this->e = new uint16_t[size];
        memcpy(this->s, other.s, size * sizeof(uint8_t));
        memcpy(this->nb, other.nb, size * sizeof(uint8_t));
        memcpy(this->ib, other.ib, size * sizeof(uint8_t));
        memcpy(this->zb, other.zb, size * sizeof(uint8_t));
        memcpy(this->m, other.m, size * sizeof(uint32_t));
        memcpy(this->e, other.e, size * sizeof(uint16_t));
        return *this;
    }

    // move assignment
    F32Array &operator=(F32Array &&other) noexcept {
        if (this == &other) return *this;

        delete[] this->s;
        delete[] this->nb;
        delete[] this->ib;
        delete[] this->zb;
        delete[] this->m;
        delete[] this->e;
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->s = other.s;
        this->nb = other.nb;
        this->ib = other.ib;
        this->zb = other.zb;
        this->m = other.m;
        this->e = other.e;
        other.s = nullptr;
        other.nb = nullptr;
        other.ib = nullptr;
        other.zb = nullptr;
        other.m = nullptr;
        other.e = nullptr;
        return *this;
    }

    ~F32Array() {
        delete[] this->s;
        delete[] this->nb;
        delete[] this->ib;
        delete[] this->zb;
        delete[] this->m;
        delete[] this->e;
    }
};

class BoolArray {
public:
    int party = -1; // only used by Julia API
    bool is_locally_public = false;
    bool is_secret_share = true;
    int size = 0;            // size of array
    uint8_t *data = nullptr; // data

    BoolArray(){};

    // Constructor for compatibility with Julia API
    BoolArray(int party_, int sz) {
        assert(party_ == nsc::ALICE || party_ == nsc::BOB || party_ == nsc::PUBLIC);
        assert(sz > 0);
        this->party = party_;
        this->is_locally_public = (party == nsc::PUBLIC);
        this->is_secret_share = true;
        this->size = sz;
        this->data = new uint8_t[sz];
    }

    BoolArray(int sz, bool is_locally_public_ = false, bool is_secret_share_ = true) {
        assert(sz > 0);
        this->is_locally_public = is_locally_public_;
        this->is_secret_share = is_secret_share_;
        this->size = sz;
        this->data = new uint8_t[sz];
    }

    // copy constructor
    BoolArray(const BoolArray &other) {
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->data = new uint8_t[size];
        memcpy(this->data, other.data, size * sizeof(uint8_t));
    }

    // move constructor
    BoolArray(BoolArray &&other) noexcept {
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->data = other.data;
        other.data = nullptr;
    }

    // copy assignment
    BoolArray &operator=(const BoolArray &other) {
        if (this == &other) return *this;

        delete[] this->data;
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->data = new uint8_t[size];
        memcpy(this->data, other.data, size * sizeof(uint8_t));
        return *this;
    }

    // move assignment
    BoolArray &operator=(BoolArray &&other) noexcept {
        if (this == &other) return *this;

        delete[] this->data;
        this->party = other.party;
        this->is_locally_public = other.is_locally_public;
        this->is_secret_share = other.is_secret_share;
        this->size = other.size;
        this->data = other.data;
        other.data = nullptr;
        return *this;
    }

    ~BoolArray() {
        delete[] this->data;
    }
};

F32Array input(NSCtool *tool, int party_, int sz, float* data_);

BoolArray input(NSCtool *tool, int party_, int sz, bool* data_);

BoolArray bool_input(NSCtool *tool, int party_, int sz, uint8_t* data_);

F32Array output_unsafe(NSCtool *tool, int party_, const F32Array& x);

BoolArray output(NSCtool *tool, int party_, const BoolArray& x);

F32Array output(NSCtool *tool, int party_, const F32Array& x);

vector<float> get_float32(const F32Array &x);

vector<uint8_t> get_bool(const BoolArray &x);

template <typename T>
std::vector<T> bit_half_filter(NSCtool *tool, int tt, int tid,
    const std::vector<std::vector<T>> *spec_vec_ptr, uint8_t *x, int x_size, uint8_t x_bits,
    uint8_t ret_bits, bool xor_in, uint8_t xor_bits, uint8_t add1_bits,
    bool variable_bitwidth = false, const int32_t *bw_y_arr = nullptr);

template<typename TO, typename TX, typename TY, bool do_square = false>
std::vector<TO> mantissa_mul(NSCtool *tool, int tid, const TX *x, const TY *y, int sz,
    uint8_t field_bits, uint8_t x_bits = 0, bool xlb_is_1 = true, uint8_t y_bits = 0,
    bool ylb_is_1 = true, bool setup_rOT = false);

template<bool do_square = false>
void setup_rOT_mul(NSCtool *tool, int tid, int sz, uint8_t field_bits, uint8_t x_bits = 0,
    uint8_t y_bits = 0);

template <typename T>
std::vector<T> bit_filter(NSCtool *tool, int tid,
    const std::vector<std::vector<T> const *> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits, uint8_t ret_bits, bool xor_in, uint8_t xor_bits = 0,
    uint8_t add1_bits = 0, bool variable_bitwidth = false, const int32_t *bw_y_arr = nullptr);

template <typename T>
std::vector<T> bit_filter(NSCtool *tool, int tid, const std::vector<std::vector<T>> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits, uint8_t ret_bits, bool xor_in, uint8_t xor_bits = 0,
    uint8_t add1_bits = 0, bool variable_bitwidth = false, const int32_t *bw_y_arr = nullptr);

F32Array filter(NSCtool *tool, int tid, const std::vector<F32Array const *> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits);

F32Array filter(NSCtool *tool, int tid, const std::vector<F32Array> &spec_vec,
    uint8_t* x, int x_size, uint8_t x_bits);

template <typename TO, typename TI>
std::vector<TO> LUT_private_fun(NSCtool *tool, int tt, int tid,
    const std::vector<TO> &spec_vec, TI* z, int z_size, uint8_t z_bits, uint8_t ret_bits,
    uint8_t xor_bits = 0, bool xor_in = false, bool carry_bit = false, uint8_t add1_bits = 0,
    const std::vector<TO> *spec_vec_2 = nullptr, int spec_2_size = 0);

template <uint8_t z_bits, typename TO, typename TI>
std::pair<std::vector<std::vector<TO>>, std::vector<uint8_t>> LUT_large_fun(NSCtool *tool,
    const std::vector<TO> &spec_vec, TI* z, int z_size, uint8_t ret_bits, uint8_t xor_bits = 0,
    uint8_t add1_bits = 0, bool do_filter = true);
} // namespace nsc


#endif // NSC_CORE__