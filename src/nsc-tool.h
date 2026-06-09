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

#ifndef NSC_TOOL__
#define NSC_TOOL__

#include <emp-tool/emp-tool.h> // for NetIO, etc
#include <emp-ot/ferret/ferret_cot.h> // Ferret OT
#include "nsc-tables.h"
#include "nsc-params.h"
#include <type_traits> // 'std::is_same' and other type functions
#include <cstdint>
#include <algorithm> // std::min, std::max
#include <functional> // std::function
#include <thread>
#include <mutex>
#include <condition_variable>
#include <iostream> // for flushing print msgs
#include <atomic> // TODO: delete

#include <filesystem>
namespace fs = std::filesystem;

#ifdef NSC_BUILD_CTRACK
    // #define CTRACK_DISABLE
    #include "extern/ctrack/include/ctrack.hpp"
    inline void summary_print(ctrack::ctrack_result_settings settings = {}) {
        #ifndef CTRACK_DISABLE
            auto res = calc_stats_and_clear(settings);
            // std::cout << "Details" << std::endl;
            // res.get_detail_table(std::cout, true);
            std::cout << "Summary" << std::endl;
            res.get_summary_table(std::cout, true);
        #endif
    }
    inline void clear_ctrack() {ctrack::clear_a_store();}
#else
    #define CTRACK
    inline void summary_print(){}
    inline void clear_ctrack() {}
#endif

#ifdef NSC_USE_LFSR
    #include "nsc-lfsr.h" // linear feedback shift register
#endif

#ifdef NSC_USE_KKOT
    #include "extern/SecFloatOTPack/secfloat-ot-pack.h"
#endif

// We assume that the block type provided by emp-tool has 128 bits of size (equal to the
// security parameter)
static_assert(sizeof(emp::block)*8 == 128);

namespace nsc {
    // Constants that depend on which headers are loaded
    #ifndef SECFLOAT_OT_PACK__
        constexpr static uint32_t OT_ROUNDS = 1;
    #else
        constexpr static uint32_t OT_ROUNDS = 2;
    #endif
    #ifndef NSC_LFSR__
        constexpr static uint32_t ROT_MSGS = 2;
    #else
        constexpr static uint32_t ROT_MSGS = 1;
    #endif

    // Helper functions
    constexpr uint64_t next_pow2m1(uint64_t x) {
        x |= x>>1;
        x |= x>>2;
        x |= x>>4;
        x |= x>>8;
        x |= x>>16;
        x |= x>>32;
        return x;
    }
    constexpr uint64_t next_pow2(uint64_t x) {
        // See https://jameshfisher.com/2018/03/30/round-up-power-2/
        if (x == 0) return 1;
        return next_pow2m1(x-1)+1;
    }

    // 'gid' is an emp::block used as a counter. On x86 it is __m128i and 'gid += s'
    // adds element-wise to both 64-bit lanes; sse2neon's int64x2_t has no such
    // operator and a builtin vector type cannot be overloaded, so do the lane
    // arithmetic by hand. Both lanes start at 0 and update symmetrically, so they
    // stay equal and the hash input matches the x86 build.
    inline void gid_add(emp::block &b, uint64_t s) {
        uint64_t lanes[2];
        memcpy(lanes, &b, sizeof(lanes));
        lanes[0] += s; lanes[1] += s;
        memcpy(&b, lanes, sizeof(lanes));
    }


class IOPack {
    public:
    #ifndef SECFLOAT_OT_PACK__
        emp::NetIO *io;
    #else
        sci::NetIO *io;
    #endif
    std::string address;
    // int party;
    int port;

    IOPack(int party_, int port_, std::string address_ = "127.0.0.1") {
        // this->party = party_;
        this->port = port_;
        #ifndef SECFLOAT_OT_PACK__
            this->io = new emp::NetIO(party_ == nsc::ALICE ? nullptr : address_.c_str(), port_,
                // false // prints "connected" msg on successful setup
                true // connects silently
            );
        #else
            this->io = new sci::NetIO(party_ == nsc::ALICE ? nullptr : address_.c_str(), port_,
                false,
                false // prints "connected" msg on successful setup
            );
        #endif
    }

    uint64_t get_comm() { return io->counter; }

    void send_data(const void * data, size_t len) {
		this->io->send_data(data, len);
        #ifndef SECFLOAT_OT_PACK__
            // flush stream, I shouldn't be doing this manually, so I think it's a bug
            this->io->flush();
            this->io->has_sent = false; // avoid flushing again if 'recv_data' is called
        #endif
	}

    void recv_data(void * data, size_t len) {
		this->io->recv_data(data, len);
	}

    ~IOPack() {
        delete io;
    }
};


// Edited from https://github.com/emp-toolkit/emp-tool/blob/master/emp-tool/utils/mitccrh.h
// template<int BatchSize>
// class PatchMITCCRH {
//     public:
// 	emp::AES_KEY scheduled_key[BatchSize];
// 	emp::block keys[BatchSize];
// 	int key_used = BatchSize;
// 	emp::block start_point;
// 	emp::block gid = emp::makeBlock(0, 0);

// 	void setS(block sin) {
// 		this->start_point = sin;
// 	}

// 	void renew_ks(emp::block gid) {
// 		this->gid = gid;
// 		renew_ks();
// 	}

// 	void renew_ks() {
// 		for(int i = 0; i < BatchSize; ++i) {
// 			keys[i] = start_point ^ gid;
//             gid++;
//         }
// 		emp::AES_opt_key_schedule<BatchSize>(keys, scheduled_key);
// 		key_used = 0;
// 	}

// 	template<int K, int H>
// 	void hash_cir(block * blks) {
// 		for(int i = 0; i < K*H; ++i)
// 			blks[i] = emp::sigma(blks[i]);
// 		hash<K, H>(blks);
// 	}

// 	template<int K, int H>
// 	void hash(block * blks) {
// 		assert(K <= BatchSize);
// 		assert(BatchSize % K == 0);
// 		if(key_used == BatchSize) renew_ks();

// 		block tmp[K*H];
// 		for(int i = 0; i < K*H; ++i)
// 			tmp[i] = blks[i];

// 		emp::ParaEnc<K,H>(tmp, scheduled_key+key_used);
// 		key_used += K;

// 		for(int i = 0; i < K*H; ++i)
// 			blks[i] = blks[i] ^ tmp[i];
// 	}
// };

// Edited from https://github.com/emp-toolkit/emp-tool/blob/master/emp-tool/utils/crh.h
template<int BatchSize>
class PatchMITCCRH {// no tweak parameter, only safe in the semi-honest setting
    public:
	emp::CRH crh = emp::CRH(emp::zero_block);
    emp::block gid = emp::makeBlock(0, 0);

	void setS(emp::block sin) {
		this->crh = emp::CRH(sin);
	}

	void renew_ks(emp::block gid) {return;}

	void renew_ks() {return;}

	template<int K, int H>
	void hash_cir(emp::block * blks) {
		static_assert(K == 1 && H == 1);
        emp::block t = blks[0];
		this->crh.permute_block(&t, 1);
		blks[0] ^= t;
	}

    template<int n>
    void H(emp::block blks[n]) {
        emp::block tmp[n];
        for (int i = 0; i < n; ++i)
            tmp[i] = blks[i];
        this->crh.permute_block(tmp, n);
        emp::xorBlocks_arr(blks, blks, tmp, n);
    }
};

// Edited from https://github.com/emp-toolkit/emp-ot/blob/master/emp-ot/cot.h
void send_ot_rand_choice(emp::FerretCOT<emp::NetIO>* ot, block* data0, block* data1,
    int64_t length, bool do_rcot = false);

// Edited from https://github.com/emp-toolkit/emp-ot/blob/master/emp-ot/cot.h
void recv_ot_rand_choice(emp::FerretCOT<emp::NetIO>* ot, block* data, bool* r,
    int64_t length, bool do_rcot = false);


class NSCtool {
public:
    int party;
    int port;
    std::string address;
    int n_channels_dir;
    int n_channels_rev;
    // Single array of pointer to comm. channels.
    IOPack *iopack[3][4] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr, nullptr};
    #ifdef SECFLOAT_OT_PACK__
        SecFloatOTPack *otpack[3][3] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
            nullptr, nullptr, nullptr};
    #endif
    // Flag array indicating which comm. channels act as senders for this party.
    bool is_sender[3][4];
    // Counter of the # of rounds used by each comm. channel. These counters should only be
    // edited by the corresponding thread.
    uint64_t rounds[3][4] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    // Total rounds used by the program as a whole. By default it is assumed that every round
    // uses thread [0][0].
    // WARN: for rounds were thread[0][0] is not used the value of rounds_total must be update
    // manually.
    uint64_t rounds_total = 0;
    // Counter of the # or rOTs consumed by each comm. channel (channels [0][3] and [1][3] only
    // compute rOTs, but do not consume them).
    uint64_t n_rOTs[3][3] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    // Ferret OT objects. 'ferret_ot[0]' uses ALICE as the sender, and 'ferret_ot[1]' uses BOB
    // as the sender
    emp::FerretCOT<emp::NetIO> *ferret_ot[2] = {nullptr, nullptr};
    std::string ot_folder = "", ot_dir_file = "", ot_rev_file = "";
    emp::block *sigma_Delta = nullptr;
    emp::block *sigma_Delta_diff = nullptr;

    // Thread pools, dir and rev and filter ([0][_], [1][_] and [2][_] respectively).
    // WARN: dir and rev threads #3 are reserved for filling the rOT arrays. Filter thread
    // #3 is not used at all.
    // WARN: 'tasks' and 'th_delete' are shared and must be protected via mutexes.
    std::thread threads[3][4];
    std::function<void(int,int)> tasks[3][4];
    bool th_delete[3][4];
    std::mutex th_mutex[3][4];
    std::condition_variable th_scheduled[3][4];

    // rOT queues
    // WARN: security parameter is taken as 128
    // WARN: all vars in this block are shared and must be protected via mutexes.
    // Mutexes and condvars for protecting the previous variables
    std::mutex send_arr_busy, recv_arr_busy;
    std::condition_variable send_arr_cv, recv_arr_cv;
    // Vars protected by 'send_arr_busy'
    uint64_t send_arr_size = 0;
    emp::block *rOT_send_arr = nullptr;
    bool send_arr_scheduled = false;
    // Vars protected by 'recv_arr_busy'
    uint64_t recv_arr_size = 0, choice_arr_size = 0;
    emp::block *rOT_recv_arr = nullptr;
    bool *rOT_choice_arr = nullptr;
    bool recv_arr_scheduled = false;

    // rOT queue vars for current size and scheduled next size.
    // WARN: This vars are lock-free, but they still need synchronization. More specifically,
    // they can only be modified when the rOT queue filling thread is NOT scheduled.
    uint64_t send_batch_size, recv_batch_size, batch_size_max;
    uint64_t send_batch_size_new = 0, recv_batch_size_new = 0;

    // Per-thread rOT buffers
    // WARN: number of choice bits is hardcoded as 8
    // # of 64-bit blocks composing a single rOT message (=sec_param/64=2)
    emp::block *rOT_send_buffer[3][3] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr};
    emp::block *rOT_recv_buffer[3][3] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr};
    bool *rOT_choice_buffer[3][3] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr};
    uint64_t send_buffer_size[3][3], recv_buffer_size[3][3], choice_buffer_size[3][3];
    uint64_t send_buffer_offset[3][3] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t recv_buffer_offset[3][3] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t choice_buffer_offset[3][3] = {0, 0, 0, 0, 0, 0, 0, 0, 0};

    // MITCCRH hash functions
    PatchMITCCRH<1> *mitccrh_hash[3][3] = {nullptr, nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr};

    // Look-up tables
    NSCtables tables;

    // Truncation cost counter // TOOD: delete
    std::atomic<uint64_t> trunc_bits = 0;

    NSCtool(int party_, std::string address_, int port_)
    :   NSCtool(party_, address_, port_, uint64_t(1) << 23)
    {}

    NSCtool(int party_, std::string address_, int port_, uint64_t batch_size_)
    :   NSCtool(party_, address_, port_, batch_size_, uint64_t(1) << 27)
    {}

    NSCtool(int party_, std::string address_, int port_, uint64_t batch_size_,
        uint64_t batch_size_max_) {
        assert(party_ == nsc::ALICE || party_ == nsc::BOB);
        assert(batch_size_ <= batch_size_max_);
        assert(batch_size_max_ <= (uint64_t(1) << (64-3)));
        this->party = party_;
        this->port = port_;
        this->address = address_;
        this->batch_size_max = batch_size_max_;
        this->send_batch_size = batch_size_;
        this->recv_batch_size = batch_size_;

        // Specify which comm. channels are senders
        // TODO: change all conditional on all files to use 'this->is_sender[tt][tid]'.
        bool is_alice = (this->party == nsc::ALICE);
        // [0][_] channels are senders for ALICE
        for (int i = 0; i < 4; i++) this->is_sender[0][i] = is_alice;
        // [1][_] channels are senders for BOB
        for (int i = 0; i < 4; i++) this->is_sender[1][i] = !is_alice;
        // // [2][_] channels are senders for ALICE
        // for (int i = 0; i < 4; i++) this->is_sender[2][i] = is_alice;
        // [2][_] channels are senders for BOB
        for (int i = 0; i < 4; i++) this->is_sender[2][i] = !is_alice;

        // Initialize communication channels
        int local_party = is_alice ? nsc::ALICE : nsc::BOB;
        int remote_party = is_alice ? nsc::BOB : nsc::ALICE;
        int use_diff_ports = 1;
        #ifndef SECFLOAT_OT_PACK__
            int imax = 4;
        #else
            int imax = 3;
        #endif
        int port_ki = this->port;
        for (int k = 0; k < 3; k++) for (int i = 0; i < imax; i++) {
            if (k == 2 && i == 3) continue; // channel [2][3] is not used at all.
            // TODO: maybe I can use the same port for all channels?
            int party_ki = this->is_sender[k][i] ? nsc::ALICE : nsc::BOB;
            this->iopack[k][i] = new IOPack(party_ki, port_ki, this->address);
            #ifdef SECFLOAT_OT_PACK__
                this->otpack[k][i] = new SecFloatOTPack(this->iopack[k][i]->io, party_ki);
            #endif
            port_ki += use_diff_ports;
        }
        #ifndef SECFLOAT_OT_PACK__
            // Filenames for storing precomputed OT data.
            this->ot_folder = is_alice ? "./ALICE_pre_ot_data/" : "./BOB_pre_ot_data/";
            this->ot_dir_file = ot_folder + (is_alice ? "ALICE_pre_ot_data_reg_send" :
                "BOB_pre_ot_data_reg_recv");
            this->ot_rev_file = ot_folder + (is_alice ? "ALICE_pre_ot_data_reg_recv" :
                "BOB_pre_ot_data_reg_send");
            // Remove folder with precomputed OT data. This data sometimes causes
            // synchronization issues over multiple sessions.
            fs::remove_all(fs::path(ot_folder));
            // Create Ferret OT objects
            this->ferret_ot[0] = new emp::FerretCOT<emp::NetIO>(
                this->is_sender[0][3] ? nsc::ALICE : nsc::BOB, 1,
                &(this->iopack[0][3]->io),
                false // non-malicious, i.e. semi-honest
                ,true, emp::ferret_b13, ot_dir_file
            );
            this->ferret_ot[1] = new emp::FerretCOT<emp::NetIO>(
                this->is_sender[1][3] ? nsc::ALICE : nsc::BOB, 1,
                &(this->iopack[1][3]->io),
                false // non-malicious, i.e. semi-honest
                ,true, emp::ferret_b13, ot_rev_file
            );
            #ifdef NSC_LFSR__
                // Compute sigma(c,Delta), where c is a vector of choice bits and sigma is a
                // linear bijection, for fixed c. We compute the function for every possible c.
                emp::block zero_block = emp::makeBlock(0, 0);
                emp::block Delta_;
                if (this->is_sender[0][3]) {
                    Delta_ = this->ferret_ot[0]->Delta;
                } else {
                    Delta_ = this->ferret_ot[1]->Delta;
                }
                // We do not support more than 16 choice bits right now.
                static_assert(nsc::OT_BW_X <= 16);
                this->sigma_Delta = new emp::block[OT_CHOICES_MAX];
                this->sigma_Delta_diff = new emp::block[OT_CHOICES_MAX];
                // For c = 0 sigma is the zero function.
                this->sigma_Delta[0] = emp::makeBlock(0, 0);
                this->sigma_Delta_diff[0] = emp::makeBlock(0, 0);
                bool choice_bits[nsc::OT_BW_X];
                static_assert(nsc::OT_BW_X <= 63); // to avoid overflow of loop index
                for (uint64_t i = 1; i < nsc::OT_CHOICES_MAX; i++) {
                    // Compute choice bits
                    uint64_t rem = i;
                    for (uint32_t j = 0; j < nsc::OT_BW_X; j++) {
                        choice_bits[j] = rem & 1;
                        rem >>= 1;
                    }
                    emp::block sigma_Delta_i = choice_bits[nsc::OT_BW_X-1] ? Delta_ : zero_block;
                    for (uint32_t j = nsc::OT_BW_X-2; true; j--) {
                        sigma_Delta_i = nsc::lfsr16_step_add(sigma_Delta_i, choice_bits[j] ?
                            Delta_ : zero_block);
                        if (j == 0) break;
                    }
                    this->sigma_Delta[i] = sigma_Delta_i;
                    // Store the difference sigma(i, Delta) - sigma(i-1, Delta) over GF(2).
                    this->sigma_Delta_diff[i] = this->sigma_Delta[i] ^ (this->sigma_Delta[i-1]);
                }
            #endif
        #endif
        // Report success on establishing connection
        std::cout << "connection established\n";

        // Start thread pool
        for (int tt = 0; tt < 3; tt++) {
            for (int tid = 0; tid < 4; tid++) {
                // No contention for 'tasks' at this point of the code
                this->tasks[tt][tid] = std::function<void(int,int)>();
            }
        }
        this->start_threads();
        for (int tt = 0; tt < 3; tt++) {
            for (int tid = 0; tid < 4; tid++) {
                if (tt == 2 && tid == 3) continue;
                if (!(this->threads[tt][tid].joinable())) {
                    printf("[%d] (tt=%d,tid=%d)\n", this->party, tt, tid);
                }
            }
        }

        #ifndef SECFLOAT_OT_PACK__
            // Fill rOT queues
            this->setup_rOT_queue();

            // Initialize MITCCRH hash functions
            emp::PRG prg;
            emp::block start_point; // 128-bit block
            for (int k = 0; k < 3; k++) {
                for (int i = 0; i < 3; i++) {
                    mitccrh_hash[k][i] = new nsc::PatchMITCCRH<1>;
                    // The random key can be generated by the rOT sender only
                    if (this->is_sender[k][i]) { //local party is sender
                        prg.random_data(&start_point, sizeof(emp::block));
                        this->iopack[k][i]->send_data(&start_point, sizeof(emp::block));
                    } else {
                        this->iopack[k][i]->recv_data(&start_point, sizeof(emp::block));
                    }
                    mitccrh_hash[k][i]->setS(start_point);
                    mitccrh_hash[k][i]->gid = emp::makeBlock(0, 0);
                }
            }
        #endif

        // Build function tables
        this->tables = NSCtables();

        // Force print all pending messages at this point
        std::cout << std::flush;
    }

    static uint8_t bitlen(uint64_t x);

    void start_threads();

    void set_task(int tt, int tid, std::function<void(int,int)>&& fun);

    void run_tasks();

    void wait_task(int tt, int tid);

    void stop_threads();

    ~NSCtool() {
        this->stop_threads();
        for (int k = 0; k < 3; k++) for (int i = 0; i < 3; i++) {
            delete[] this->rOT_send_buffer[k][i];
            delete[] this->rOT_recv_buffer[k][i];
            delete[] this->rOT_choice_buffer[k][i];
            delete this->mitccrh_hash[k][i];
            #ifdef SECFLOAT_OT_PACK__
                delete this->otpack[k][i];
            #endif
        }
        delete[] this->rOT_send_arr;
        delete[] this->rOT_recv_arr;
        delete[] this->rOT_choice_arr;
        for (int k = 0; k < 3; k++) for (int i = 0; i < 4; i++) {
            delete this->iopack[k][i];
        }
        #ifndef SECFLOAT_OT_PACK__
            delete[] this->sigma_Delta;
            delete[] this->sigma_Delta_diff;
            // Create folder with precomputed OT data. The Ferret objects use this folder on
            // destruction.
            fs::create_directory(fs::path(ot_folder));
            delete this->ferret_ot[0];
            delete this->ferret_ot[1];
            // Remove folder with precomputed OT data. This data sometimes causes
            // synchronization issues over multiple sessions.
            fs::remove_all(fs::path(ot_folder));
        #endif
    }

    // Copy construction and copy-assignment should not be allowed for objects handling threads
    NSCtool(NSCtool const &)=delete;
    NSCtool& operator=(NSCtool const&)=delete;


    uint64_t get_full_comm(bool include_rOTs = false);

    uint64_t get_full_rounds();

    std::pair<uint64_t, uint64_t> get_full_n_rOTs();

    void extend_rOT_queue_size(int tt, int tid, uint64_t size_new);

    void rand_OT(int tt, int tid, emp::block *spec_0, emp::block *spec_1, bool *x,
        emp::block *y, int32_t sz);

    void compute_rOT(int tt, int tid, uint64_t n_rOTs);

    void setup_rOT_queue();

    void schedule_rOT_batch(bool is_sender, uint64_t batch_n, bool wait);

    void fill_rOT_send_buffer_unsafe(int tt, int tid, uint64_t sz, const int bw_x);

    void fill_rOT_recv_buffer_unsafe(int tt, int tid, uint64_t sz, const int bw_x);

    void setup_rOT_threads(uint64_t sz, int bw_x_dir_0 = 0, int bw_x_dir_1 = 0,
        int bw_x_dir_2 = 0, int bw_x_rev_0 = 0, int bw_x_rev_1 = 0, int bw_x_rev_2 = 0);

    template <int32_t bw_x, typename T, typename TC>
    void get_rOT_masks(int tt, int tid, T **rOT_spec, TC *rOT_x, T *rOT_y, int32_t sz,
        int32_t bw_y);

    template <typename T, typename TC>
    void get_rOT_masks(int tt, int tid, T **rOT_spec, TC *rOT_x, T *rOT_y, int32_t sz,
        int32_t bw_x, int32_t bw_y);

    template <typename T>
    void pack_and_send(IOPack *io, T *data, int32_t sz, int32_t n_bits,
        bool variable_bitwidth = false, const int32_t *n_bit_arr = nullptr);

    template <typename T>
    void recv_and_unpack(IOPack *io, T *data, int32_t sz, int32_t n_bits,
        bool variable_bitwidth = false, const int32_t *n_bit_arr = nullptr);

    template <typename T, typename TC>
    void do_OT(int tt, int tid, T **spec, TC *x, T *y, int32_t sz, int32_t bw_x, int32_t bw_y);

    template <typename T, typename TC>
    void fast_OT(int tt, int tid, T **spec, TC *x, T *y, uint64_t sz, int32_t bw_x,
        int32_t bw_y, bool variable_bitwidth = false, const int32_t *bw_y_arr = nullptr,
        bool do_COT = false);

    template <typename T>
    std::vector<T> do_COT(int tt, int tid, std::vector<T> *spec_vec, uint8_t *x, int x_size,
        uint8_t ret_bits, bool variable_bitwidth, const int32_t *bw_y_arr);
};
} // namespace nsc

#endif // NSC_TOOL__