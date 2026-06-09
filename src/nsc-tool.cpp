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

#include "nsc-tool.h"

using namespace nsc;

// Edited from https://github.com/emp-toolkit/emp-ot/blob/master/emp-ot/cot.h
void nsc::send_ot_rand_choice(emp::FerretCOT<emp::NetIO>* ot, block* data0, block* data1,
    int64_t length, bool do_rcot) {
    ot->rcot(data0, length);
    if (do_rcot) return; // otherwise we convert rcot to rot
    // memcpy(data1, data0, length*sizeof(emp::block));
    // for(int64_t i = 0; i < length; i++) data1[i] ^= ot->Delta;
    emp::block s; ot->prg.random_block(&s, 1);
    ot->io->send_block(&s,1);
    ot->io->flush();

    // TODO: is it OK to use a CR hash (semi-honest case)?
    // ot->mitccrh.setS(s);
    nsc::PatchMITCCRH<1> new_hash = nsc::PatchMITCCRH<1>();
    new_hash.setS(s);
    new_hash.gid = emp::makeBlock(0, 0);

    block pad[emp::ot_bsize*2];
    for(int64_t i = 0; i < length; i+=emp::ot_bsize) {
        int64_t n_b = min(i+emp::ot_bsize, length);
        for(int64_t j = i; j < n_b; ++j) {
            pad[2*(j-i)] = data0[j];
            pad[2*(j-i)+1] = data0[j] ^ ot->Delta;
        }
        // ot->mitccrh.template hash<emp::ot_bsize, 2>(pad);
        new_hash.template H<emp::ot_bsize*2>(pad);
        for(int64_t j = i; j < n_b; ++j) {
            data0[j] = pad[2*(j-i)];
            data1[j] = pad[2*(j-i)+1];
        }
    }
}

// Edited from https://github.com/emp-toolkit/emp-ot/blob/master/emp-ot/cot.h
void nsc::recv_ot_rand_choice(emp::FerretCOT<emp::NetIO>* ot, block* data, bool* r,
    int64_t length, bool do_rcot) {
    ot->rcot(data, length);
    for (int64_t i = 0; i < length; ++i) {
        r[i] = emp::getLSB(data[i]);
    }
    if (do_rcot) return; // otherwise we convert rcot to rot
    block s;
    ot->io->recv_block(&s,1);
    ot->io->flush();

    // TODO: is it OK to use a CR hash (semi-honest case)?
    // ot->mitccrh.setS(s);
    nsc::PatchMITCCRH<1> new_hash = nsc::PatchMITCCRH<1>();
    new_hash.setS(s);
    new_hash.gid = emp::makeBlock(0, 0);

    block pad[emp::ot_bsize];
    for(int64_t i = 0; i < length; i+=emp::ot_bsize) {
        int64_t n_b = min(emp::ot_bsize,length-i);
        memcpy(pad, data+i, n_b*sizeof(block));
        // ot->mitccrh.template hash<emp::ot_bsize, 1>(pad);
        new_hash.template H<emp::ot_bsize>(pad);
        memcpy(data+i, pad, n_b*sizeof(block));
    }
}

// uint8_t NSCtool::bitlen(uint64_t x) {
//     uint8_t bits;
//     for(bits = 0; x != 0; ++bits) x >>= 1;
//     return bits;
// }

void NSCtool::start_threads() {
    // Initialize dir and rev threads.
    // WARN: this function can only be called once before stopping threads,
    // otherwise shit will break
    for (int tt = 0; tt < 3; tt++) {
        for (int tid = 0; tid < 4; tid++) {
            // No contention for 'th_delete' at this point of the code
            this->th_delete[tt][tid] = false;
            if (tt == 2 && tid == 3) {
                // Thread [2][3] is not used
                continue;
            }
            // std::thread should not be initialized with an rvalue, except if it's a lambda
            this->threads[tt][tid] = std::move(std::thread([tool=this, tt, tid](){
                bool do_loop = true;
                std::function<bool()> cond = [tool, tt, tid]{
                    return (tool->th_delete[tt][tid] || bool(tool->tasks[tt][tid]));};
                std::unique_lock lck(tool->th_mutex[tt][tid], std::defer_lock);
                while (do_loop) {
                    lck.lock();
                    tool->th_scheduled[tt][tid].wait(lck, cond);
                    if (tool->th_delete[tt][tid]) {
                        do_loop = false;
                    } else {
                        if (PARALLEL_EXECUTION) {
                            (tool->tasks[tt][tid])(tt, tid); // execute function
                            tool->tasks[tt][tid] = std::function<void(int,int)>();
                        }
                    }
                    lck.unlock();
                    tool->th_scheduled[tt][tid].notify_all();
                }
            }));
        }
    }
}

void NSCtool::set_task(int tt, int tid, std::function<void(int,int)>&& fun) {
    // WARN: input function must be an rvalue, because it will be moved
    assert(0 <= tt && tt < 3 && 0 <= tid && tid < 4);
    assert(tt != 2 || tid != 3); // thread[2][3] does not exist
    {
        std::lock_guard lck(this->th_mutex[tt][tid]);
        assert(!bool(this->tasks[tt][tid]));
        this->tasks[tt][tid] = fun;
    }
}

void NSCtool::run_tasks() {
    bool wait_flags[3][3];
    for (int tt = 0; tt < 3; tt++) {
        for (int tid = 0; tid < 3; tid++) {
            bool fun_is_set;
            {
                std::lock_guard lck(this->th_mutex[tt][tid]);
                fun_is_set = bool(this->tasks[tt][tid]);
            }
            if (fun_is_set) {
                assert(tt != 2 || !wait_flags[0][tid]);
                assert(tt != 2 || !wait_flags[1][tid]);
                wait_flags[tt][tid] = true;
                this->th_scheduled[tt][tid].notify_all();
            } else {
                wait_flags[tt][tid] = false;
            }
        }
    }
    for (int tt = 0; tt < 3; tt++) {
        for (int tid = 0; tid < 3; tid++) {
            if (wait_flags[tt][tid]) this->wait_task(tt, tid);
        }
    }
}

void NSCtool::wait_task(int tt, int tid) {
    std::unique_lock lck(this->th_mutex[tt][tid]);
    if (!bool(this->tasks[tt][tid])) {lck.unlock(); return;}
    if (PARALLEL_EXECUTION) {
        this->th_scheduled[tt][tid].wait(lck, [tool=this, tt, tid]{
            return !bool(tool->tasks[tt][tid]);});
    } else {
        (this->tasks[tt][tid])(tt, tid);
        this->tasks[tt][tid] = std::function<void(int,int)>();
    }
    lck.unlock();
}

void NSCtool::stop_threads() {
    // Wait for threads to and tasks and order them to stop
    // WARN: The 'delete' flag must be set before the 'scheduled' flag, otherwise the last task
    // may be executed again!
    // Delete manager threada (tt=2) first, just in case.
    for (int tt = 2; tt >= 0; tt--) {
        for (int tid = 0; tid < 4; tid++) {
            if (tt == 2 && tid == 3) continue;
            if (tt == 2 && tid == 3) {
                // Thread [2][3] is not used
                continue;
            } else if (this->threads[tt][tid].joinable()) {
                this->wait_task(tt, tid); // wait for task pointer to be deleted
                {
                    std::lock_guard lck(this->th_mutex[tt][tid]);
                    this->th_delete[tt][tid] = true;
                }
                this->th_scheduled[tt][tid].notify_all();
                this->threads[tt][tid].join();
            }
        }
    }
}

uint64_t NSCtool::get_full_comm(bool include_rOTs) {
    int imax = include_rOTs ? 4 : 3;
    uint64_t ret = 0;
    for (int k = 0; k < 3; k++) for (int i = 0; i < imax; i++) {
        if (k == 2 && i == 3) continue; // thread [2][3] is never used.
        {
            std::lock_guard lck(this->th_mutex[k][i]);
            ret += this->iopack[k][i]->get_comm();
        }
    }
    return ret;
}

uint64_t NSCtool::get_full_rounds() {
    return this->rounds_total;
}

std::pair<uint64_t,uint64_t> NSCtool::get_full_n_rOTs() {
    uint64_t ret_send = 0, ret_recv = 0;
    for (int k = 0; k < 3; k++) for (int i = 0; i < 3; i++) {
        if (k == 2 && i == 3) continue; // thread [2][3] is never used.
        uint64_t n_rOT_ki = 0;
        {
            std::lock_guard lck(this->th_mutex[k][i]);
            n_rOT_ki = this->n_rOTs[k][i];
        }
        if (this->is_sender[k][i]) {
            ret_send += n_rOT_ki;
        } else {
            ret_recv += n_rOT_ki;
        }
    }
    return {ret_send, ret_recv};
}

void NSCtool::extend_rOT_queue_size(int tt, int tid, uint64_t new_size) {
    assert(tt == 0 || tt == 1);
    assert(tid == 3);
    assert(new_size <= this->batch_size_max);
    // Allocate for the larger batch size
    if (this->is_sender[tt][tid]) { // local party is the sender
        std::lock_guard lck(this->send_arr_busy);
        assert(this->send_batch_size < new_size);
        this->send_batch_size = new_size;
        emp::block *send_arr_new = new emp::block[2*(this->send_batch_size)*ROT_MSGS];
        memcpy(send_arr_new, this->rOT_send_arr,
            (this->send_arr_size)*sizeof(emp::block));
        delete[] this->rOT_send_arr;
        this->rOT_send_arr = send_arr_new;
        send_arr_new = nullptr;
    } else { // local party is the receiver
        std::lock_guard lck(this->recv_arr_busy);
        assert(this->recv_batch_size < new_size);
        this->recv_batch_size = new_size;
        emp::block *recv_arr_new = new emp::block[2*(this->recv_batch_size)];
        bool *choice_arr_new = new bool[2*(this->recv_batch_size)];
        memcpy(recv_arr_new, this->rOT_recv_arr,
            (this->recv_arr_size)*sizeof(emp::block));
        memcpy(choice_arr_new, this->rOT_choice_arr,
            (this->choice_arr_size)*sizeof(bool));
        delete[] this->rOT_recv_arr;
        delete[] this->rOT_choice_arr;
        this->rOT_recv_arr = recv_arr_new;
        this->rOT_choice_arr = choice_arr_new;
        recv_arr_new = nullptr;
        choice_arr_new = nullptr;
    }
}

void NSCtool::rand_OT(int tt, int tid, emp::block *spec_0, emp::block *spec_1, bool *x,
    emp::block *y, int32_t sz) {
    // Perform OT with random msgs, but you must still provide the choice bits
    // Asserts are performed by the non-random OT function
    assert(tt == 0 || tt == 1);
    assert(tid == 3);
    emp::FerretCOT<emp::NetIO> *ote = this->ferret_ot[tt];
    // Perform OT over random inputs
    // TODO: update if-block conditions to use 'tool->is_sender' instead
    #ifndef NSC_LFSR__
        if (this->is_sender[tt][tid]) { // local party is the sender
            nsc::send_ot_rand_choice(ote, spec_0, spec_1, sz);
        } else { // local party is the receiver
            nsc::recv_ot_rand_choice(ote, y, x, sz);
        }
    #else
        if (this->is_sender[tt][tid]) { // local party is the sender
            nsc::send_ot_rand_choice(ote, spec_0, nullptr, sz, true);
        } else { // local party is the receiver
            nsc::recv_ot_rand_choice(ote, y, x, sz, true);
        }
    #endif
    ote->io->flush();

    // OT takes two rounds //TODO: confirm this
    this->rounds[tt][tid]+=2; // no other thread should be editing this entry
}

void NSCtool::compute_rOT(int tt, int tid, uint64_t n_rOTs) {
    assert(tt == 0 || tt == 1);
    assert(tid == 3);
    if (this->is_sender[tt][tid]) { // local party is the sender
        // Send local new batch size, and receive size of the remote one.
        uint64_t bsn_send = this->send_batch_size_new;
        uint64_t bsn_recv = bsn_send; // ideally, 'bsn_send==bsn_recv'
        this->iopack[tt][tid]->send_data(&bsn_send, sizeof(uint64_t));
        this->iopack[tt][tid]->recv_data(&bsn_recv, sizeof(uint64_t));
        this->rounds[tt][tid]++; // no other thread should be editing this entry
        bsn_send = std::max(bsn_send, bsn_recv);
        if (bsn_send > this->send_batch_size) extend_rOT_queue_size(tt, tid, bsn_send);

        emp::block *rOT_masks_0 = new emp::block[n_rOTs];
        emp::block *rOT_masks_1 = nullptr;
        #ifndef NSC_LFSR__
            rOT_masks_1 = new emp::block[n_rOTs];
        #endif
        rand_OT(tt, tid, rOT_masks_0, rOT_masks_1, nullptr, nullptr, n_rOTs);
        {
            std::lock_guard lck(this->send_arr_busy);
            assert(this->send_arr_scheduled);

            // Send local queue size, and receive size of the remote one
            uint64_t cs = this->send_arr_size;
            uint64_t cr = cs/ROT_MSGS; // ideally, this should be the size of the remote queue
            this->iopack[tt][tid]->send_data(&cs, sizeof(uint64_t));
            this->iopack[tt][tid]->recv_data(&cr, sizeof(uint64_t));
            this->rounds[tt][tid]++; // no other thread should be editing this entry

            // Verify that we will not write outside of allocated memory
            assert(cs + ROT_MSGS*n_rOTs <= 2*(this->send_batch_size)*ROT_MSGS);

            // If local queue is larger than remote one, we must place these extra elements
            // after the new ones, to avoid loss of synchronism with the remote queue.
            uint64_t k = cs;
            if (cs > ROT_MSGS*cr) {
                k = ROT_MSGS*cr;
                uint64_t move_n = cs - k;
                // We use 'memmove' instead of 'memcpy' because there may be overlap between
                // the source and destination ranges.
                memmove(&(this->rOT_send_arr[k+(ROT_MSGS*n_rOTs)]), &(this->rOT_send_arr[k]),
                    move_n * sizeof(emp::block));
            }

            // Copy new rOTs to the main queue
            #ifndef NSC_LFSR__
                static_assert(ROT_MSGS == 2);
                for (uint64_t i = 0; i < n_rOTs; i++) {
                    this->rOT_send_arr[k] = rOT_masks_0[i];
                    this->rOT_send_arr[k+1] = rOT_masks_1[i];
                    k += 2;
                }
            #else
                static_assert(ROT_MSGS == 1);
                memcpy(&(this->rOT_send_arr[k]), rOT_masks_0, n_rOTs * sizeof(emp::block));
            #endif

            // Update size and flag
            this->send_arr_size += ROT_MSGS*n_rOTs;
            this->send_arr_scheduled = false;
        }
        this->send_arr_cv.notify_all();
        delete[] rOT_masks_0;
        delete[] rOT_masks_1;
    } else { // local party is the receiver
        // Send local new batch size, and receive size of the remote one.
        uint64_t bsn_recv = this->recv_batch_size_new;
        uint64_t bsn_send = bsn_recv; // ideally, 'bsn_send==bsn_recv'
        this->iopack[tt][tid]->recv_data(&bsn_send, sizeof(uint64_t));
        this->iopack[tt][tid]->send_data(&bsn_recv, sizeof(uint64_t));
        this->rounds[tt][tid]++; // no other thread should be editing this entry
        bsn_recv = std::max(bsn_send, bsn_recv);
        if (bsn_recv > this->recv_batch_size) extend_rOT_queue_size(tt, tid, bsn_recv);

        emp::block *rOT_mask = new emp::block[n_rOTs];
        bool *rOT_choice = new bool[n_rOTs];
        rand_OT(tt, tid, nullptr, nullptr, rOT_choice, rOT_mask, n_rOTs);
        {
            std::lock_guard lck(this->recv_arr_busy);
            assert(this->recv_arr_scheduled);

            // Send local queue size, and receive size of the remote one
            uint64_t cr = this->recv_arr_size;
            uint64_t cs = cr*ROT_MSGS; // ideally, this should be the size of the remote queue
            this->iopack[tt][tid]->recv_data(&cs, sizeof(uint64_t));
            this->iopack[tt][tid]->send_data(&cr, sizeof(uint64_t));
            this->rounds[tt][tid]++; // no other thread should be editing this entry

            // Verify that we will not write outside of allocated memory
            assert(this->recv_arr_size + n_rOTs <= 2*(this->recv_batch_size));
            assert(this->choice_arr_size + n_rOTs <= 2*(this->recv_batch_size));

            // If local queue is larger than remote one, we must place these extra elements
            // after the new ones, to avoid loss of synchronism with the remote queue.
            uint64_t k = cr;
            if (cr > cs/ROT_MSGS) {
                k = cs/ROT_MSGS;
                uint64_t move_n = cr - k;
                // We use 'memmove' instead of 'memcpy' because there may be overlap between
                // the source and destination ranges.
                memmove(&(this->rOT_recv_arr[k+n_rOTs]), &(this->rOT_recv_arr[k]),
                    move_n * sizeof(emp::block));
                memmove(&(this->rOT_choice_arr[k+n_rOTs]), &(this->rOT_choice_arr[k]),
                    move_n * sizeof(bool));
            }

            // Copy new rOTs to the main queues
            memcpy(&(this->rOT_recv_arr[k]), rOT_mask, n_rOTs * sizeof(emp::block));
            memcpy(&(this->rOT_choice_arr[k]), rOT_choice, n_rOTs * sizeof(bool));

            // Update sizes and flag
            this->recv_arr_size += n_rOTs;
            this->choice_arr_size += n_rOTs;
            this->recv_arr_scheduled = false;
        }
        this->recv_arr_cv.notify_all();
        delete[] rOT_mask;
        delete[] rOT_choice;
    }
}

void NSCtool::setup_rOT_queue() {
    //WARN: this function should be used only once, during the initialization of the
    // 'NSCtool' object.
    uint64_t send_batch_n, recv_batch_n;
    {
        std::lock_guard lck(this->send_arr_busy);
        assert(!(this->send_arr_scheduled));
        send_batch_n = 2*(this->send_batch_size);
        this->rOT_send_arr = new emp::block[send_batch_n*ROT_MSGS];
        this->send_arr_scheduled = true;
    }
    {
        std::lock_guard lck(this->recv_arr_busy);
        assert(!(this->recv_arr_scheduled));
        recv_batch_n = 2*(this->recv_batch_size);
        this->rOT_recv_arr = new emp::block[recv_batch_n];
        this->rOT_choice_arr = new bool[recv_batch_n];
        this->recv_arr_scheduled = true;
    }
    // Set the array filling tasks
    this->set_task(0, 3, [tool=this, send_batch_n, recv_batch_n](int tt, int tid){
        uint64_t batch_n = (tool->is_sender[tt][tid]) ?
            send_batch_n : recv_batch_n;
        tool->compute_rOT(tt, tid, batch_n);});
    this->set_task(1, 3, [tool=this, send_batch_n, recv_batch_n](int tt, int tid){
        uint64_t batch_n = (tool->is_sender[tt][tid]) ?
            send_batch_n : recv_batch_n;
        tool->compute_rOT(tt, tid, batch_n);});
    // Start the tasks and wait for them to finish
    this->th_scheduled[0][3].notify_all(); this->th_scheduled[1][3].notify_all();
    this->wait_task(0, 3); this->wait_task(1, 3);
}

void NSCtool::schedule_rOT_batch(bool is_sender_, uint64_t batch_n, bool wait) {
    int tt = (this->party == nsc::ALICE) ? (!is_sender_) : is_sender_;
    // Array filling task may be in the cleanup phase after releasing the lock, wait
    // for it to finish, the cleanup should be fast
    this->wait_task(tt, 3);
    this->set_task(tt, 3, [tool=this, batch_n](int tt, int tid){
        tool->compute_rOT(tt, tid, batch_n);});
    this->th_scheduled[tt][3].notify_all();
    if (wait) this->wait_task(tt, 3);
}

void NSCtool::fill_rOT_send_buffer_unsafe(int tt, int tid, uint64_t sz, const int bw_x) {
#ifndef SECFLOAT_OT_PACK__
    if (bw_x <= 0) return; // no need to fill buffer
    assert(sz > 0);
    assert(this->rOT_send_buffer[tt][tid] == nullptr);
    uint64_t buffer_size = sz*bw_x*ROT_MSGS;
    std::unique_lock<std::mutex> lck(this->send_arr_busy);
    if (buffer_size > this->batch_size_max) {
        // Vector size is too large. TODO: Give an error message
        throw;
    }

    if constexpr(REFILL_ROT_BUFFER) {
        // Check if there are not enough rOTs for the buffer.
        if (buffer_size > this->send_arr_size && this->send_arr_scheduled) {
            // Not enough rOTs, but a new batch is scheduled. Wait for it.
            this->send_arr_cv.wait(lck, [tool=this]{return !(tool->send_arr_scheduled);});
            // Increase queue size on next refill
            this->send_batch_size_new = 2*(this->send_batch_size);
        }

        if (buffer_size > this->send_arr_size) {
            // rOT is too large or the batches are being spent too quickly. Either way, we
            // should increase the batch size
            uint64_t new_size = std::max(nsc::next_pow2(buffer_size/ROT_MSGS),
                2*(this->send_batch_size));
            new_size = std::min(this->batch_size_max, new_size);
            if (new_size < this->send_batch_size) {
                // This shouldn't happen unless we're overflowing (or close to). We throw.
                throw;
            }
            this->send_batch_size_new = new_size;
            // We still need to schedule a new batch to fill the buffer.
            if (buffer_size/ROT_MSGS > this->send_batch_size_new) {
                // A new batch wouldn't be large enough to fill buffer. This should never happen.
                throw;
            }
            // Schedule a new batch of rOTs and wait for it ('this->send_arr_scheduled' should
            // be false right now). We must release the lock so that the other can compute the
            // rOT batch, but we also must take the lock again at the end to fill the buffer.
            uint64_t batch_n = this->send_batch_size_new;
            this->send_arr_scheduled = true;
            lck.unlock();
            schedule_rOT_batch(true, batch_n, true);
            lck.lock();
        }
    }

    // Move rOTs to thread buffer
    this->rOT_send_buffer[tt][tid] = new emp::block[buffer_size];
    this->send_buffer_size[tt][tid] = buffer_size;
    memcpy(this->rOT_send_buffer[tt][tid],
        &(this->rOT_send_arr[this->send_arr_size-buffer_size]),
        buffer_size * sizeof(emp::block));
    this->send_arr_size -= buffer_size;
    // Add the amount of consumed rOTs to counter
    this->n_rOTs[tt][tid] += sz*bw_x;

    if constexpr(REFILL_ROT_BUFFER) {
        // If the shared array of rOTs is running low and a new batch has not been scheduled
        // yet, we gotta do it ourselves here
        if (this->send_arr_size <= (this->send_batch_size)*ROT_MSGS &&
            !(this->send_arr_scheduled)) {
            uint64_t batch_n = this->send_batch_size;
            this->send_arr_scheduled = true;
            lck.unlock();
            schedule_rOT_batch(true, batch_n, WAIT_ROT_BATCH_TASK);
        } else {
            lck.unlock();
        }
    }
#endif
}

void NSCtool::fill_rOT_recv_buffer_unsafe(int tt, int tid, uint64_t sz, const int bw_x) {
#ifndef SECFLOAT_OT_PACK__
    if (bw_x <= 0) return; // no need to fill buffer
    assert(sz > 0);
    assert(this->rOT_recv_buffer[tt][tid] == nullptr);
    assert(this->rOT_choice_buffer[tt][tid] == nullptr);
    uint64_t buffer_size = sz*bw_x;
    std::unique_lock<std::mutex> lck(this->recv_arr_busy);
    if (buffer_size > this->batch_size_max) {
        // Vector size is too large. TODO: Give an error message
        throw;
    }

    if constexpr(REFILL_ROT_BUFFER) {
        // Check if there are not enough rOTs for the buffer.
        if (buffer_size > this->recv_arr_size && this->recv_arr_scheduled) {
            // Not enough rOTs, but a new batch is scheduled. Wait for it.
            this->recv_arr_cv.wait(lck, [tool=this]{return !(tool->recv_arr_scheduled);});
            // Increase queue size on next refill
            this->recv_batch_size_new = 2*(this->recv_batch_size);
        }

        if (buffer_size > this->recv_arr_size) {
            // rOT is too large or the batches are being spent too quickly. Either way, we
            // should increase the batch size
            uint64_t new_size = std::max(nsc::next_pow2(buffer_size),
                2*(this->recv_batch_size));
            new_size = std::min(this->batch_size_max, new_size);
            if (new_size < this->recv_batch_size) {
                // This shouldn't happen unless we're overflowing (or close to). We throw.
                throw;
            }
            this->recv_batch_size_new = new_size;
            // We still need to schedule a new batch to fill the buffer.
            if (buffer_size > this->recv_batch_size_new) {
                // A new batch wouldn't be large enough to fill buffer. This should never happen.
                throw;
            }
            // Schedule a new batch of rOTs and wait for it ('this->recv_arr_scheduled' should
            // be false right now). We must release the lock so that the other can compute the
            // rOT batch, but we also must take the lock again at the end to fill the buffer.
            uint64_t batch_n = this->recv_batch_size_new;
            this->recv_arr_scheduled = true;
            lck.unlock();
            schedule_rOT_batch(false, batch_n, true);
            lck.lock();
        }
    }

    // Move rOTs to thread buffer
    this->rOT_recv_buffer[tt][tid] = new emp::block[buffer_size];
    this->recv_buffer_size[tt][tid] = buffer_size;
    memcpy(this->rOT_recv_buffer[tt][tid],
        &(this->rOT_recv_arr[this->recv_arr_size-buffer_size]),
        buffer_size * sizeof(emp::block));
    this->recv_arr_size -= buffer_size;
    this->rOT_choice_buffer[tt][tid] = new bool[buffer_size];
    this->choice_buffer_size[tt][tid] = buffer_size;
    memcpy(this->rOT_choice_buffer[tt][tid],
        &(this->rOT_choice_arr[this->choice_arr_size-buffer_size]), buffer_size * sizeof(bool));
    this->choice_arr_size -= buffer_size;
    // Add the amount of consumed rOTs to counter
    this->n_rOTs[tt][tid] += sz*bw_x;

    if constexpr(REFILL_ROT_BUFFER) {
        // If the shared array of rOTs is running low and a new batch has not been scheduled
        // yet, we gotta do it ourselves here
        if (this->recv_arr_size <= this->recv_batch_size && !(this->recv_arr_scheduled)) {
            uint64_t batch_n = this->recv_batch_size;
            this->recv_arr_scheduled = true;
            lck.unlock();
            schedule_rOT_batch(false, batch_n, WAIT_ROT_BATCH_TASK);
        }else {
            lck.unlock();
        }
    }
#endif
}

void NSCtool::setup_rOT_threads(uint64_t sz, int bw_x_dir_0, int bw_x_dir_1,
    int bw_x_dir_2, int bw_x_rev_0, int bw_x_rev_1, int bw_x_rev_2) {
    #ifndef SECFLOAT_OT_PACK__
        // Fill rOT buffers in order
        if (this->party == nsc::ALICE) { // ALICE uses direct threads to send
            this->fill_rOT_send_buffer_unsafe(0, 0, sz, bw_x_dir_0);
            this->fill_rOT_send_buffer_unsafe(0, 1, sz, bw_x_dir_1);
            this->fill_rOT_send_buffer_unsafe(0, 2, sz, bw_x_dir_2);
            this->fill_rOT_recv_buffer_unsafe(1, 0, sz, bw_x_rev_0);
            this->fill_rOT_recv_buffer_unsafe(1, 1, sz, bw_x_rev_1);
            this->fill_rOT_recv_buffer_unsafe(1, 2, sz, bw_x_rev_2);
        } else { // BOB uses reverse threads to send
            this->fill_rOT_recv_buffer_unsafe(0, 0, sz, bw_x_dir_0);
            this->fill_rOT_recv_buffer_unsafe(0, 1, sz, bw_x_dir_1);
            this->fill_rOT_recv_buffer_unsafe(0, 2, sz, bw_x_dir_2);
            this->fill_rOT_send_buffer_unsafe(1, 0, sz, bw_x_rev_0);
            this->fill_rOT_send_buffer_unsafe(1, 1, sz, bw_x_rev_1);
            this->fill_rOT_send_buffer_unsafe(1, 2, sz, bw_x_rev_2);
        }
    #endif
}

template <int32_t bw_x, typename T, typename TC>
void NSCtool::get_rOT_masks(int tt, int tid, T **rOT_spec, TC *rOT_x, T *rOT_y, int32_t sz,
    int32_t bw_y) {
    // assert(tt == 0 || tt == 1);
    if (this->is_sender[tt][tid]) {
        assert(rOT_x == nullptr);
        assert(rOT_y == nullptr);
    } else {
        assert(rOT_spec == nullptr);
    }
    static_assert(1 <= bw_x && bw_x <= nsc::OT_BW_X);
    constexpr int32_t T_size = sizeof(T) * 8;
    constexpr int32_t TC_size = sizeof(TC) * 8;
    static_assert(bw_x <= TC_size);
    assert(bw_y <= T_size);
    assert(bw_y <= 64); // We do not support messages larger than 64 bits.
    // We do not support choice vars using more than 64 bits of storage.
    static_assert(TC_size <= 64);

    TC mask_x = ((bw_x == (sizeof(TC) * 8)) ? -TC(1) : ((TC(1) << bw_x) - 1));
    uint64_t mask_y = ((bw_y == (sizeof(uint64_t) * 8)) ?
        -uint64_t(1) : ((uint64_t(1) << bw_y) - 1));
    uint64_t N = (uint64_t(1) << bw_x);

    PatchMITCCRH<1> *mitccrh = this->mitccrh_hash[tt][tid];
    emp::block gid = mitccrh->gid;

    if (this->is_sender[tt][tid]) { // local party is the sender
        assert(this->rOT_send_buffer[tt][tid] != nullptr);
        assert(this->send_buffer_size[tt][tid] >= sz*bw_x*ROT_MSGS);
        emp::block *send_buffer =
            &(this->rOT_send_buffer[tt][tid][this->send_buffer_offset[tt][tid]]);
        bool choice_bits[bw_x];
        int k_step = bw_x*ROT_MSGS;
        int c = 0;
        for (int32_t k = 0; k < sz; k++) {
            // Compute 1-N rOTs
            #ifdef NSC_LFSR__
                emp::block hash_offset;
                hash_offset = send_buffer[c];
                c += ROT_MSGS;
                for (int32_t j = 1; j < bw_x; j++) {
                    hash_offset = nsc::lfsr16_step_add(hash_offset, send_buffer[c]);
                    c += ROT_MSGS;
                }
                c -= k_step;
            #endif
            for (uint64_t i = 0; i < N; i++) {
                // Compute choice bits
                #ifndef NSC_LFSR__
                    TC rem = i; //WARN: convert to TC lest we get the wrong encoding!
                    for (int32_t j = 0; j < bw_x; j++) {
                        choice_bits[j] = rem & 1;
                        rem >>= 1;
                    }
                    int offset = choice_bits[0] ? 1 : 0;
                #endif
                if constexpr(//true ||
                #ifndef NSC_LFSR__
                    bw_x > 1
                #else
                    true
                #endif
                ) {
                    #ifndef NSC_LFSR__
                        emp::block hash_in = send_buffer[c+offset];
                        c += ROT_MSGS;
                        for (int32_t j = 1; j < bw_x; j++) {
                            offset = choice_bits[j] ? 1 : 0;
                            hash_in ^= send_buffer[c+offset];
                            c += ROT_MSGS;
                        }
                    #else
                        emp::block hash_in = hash_offset ^ (this->sigma_Delta[i]);
                    #endif
                    mitccrh->renew_ks(gid); // doing it manually is a bit faster, idk why
                    mitccrh->template hash_cir<1,1>(&hash_in);
                    // Cast pointers as 'char*' to satisfy strict aliasing.
                    memcpy((char*)&(rOT_spec[k][i]), (char*)&hash_in, sizeof(T));
                    rOT_spec[k][i] &= mask_y;
                    nsc::gid_add(gid, 1);
                    #ifndef NSC_LFSR__
                        c -= k_step;
                    #endif
                } else {
                    #ifndef NSC_LFSR__
                        memcpy((char*)&(rOT_spec[k][i]),
                            (char*)&(send_buffer[c+offset]), sizeof(T));
                        rOT_spec[k][i] &= mask_y;
                    #endif
                }
            }
            c += k_step;
        }
        if (this->send_buffer_size[tt][tid] == sz*bw_x*ROT_MSGS) {
            delete[] this->rOT_send_buffer[tt][tid];
            this->rOT_send_buffer[tt][tid] = nullptr;
            this->send_buffer_size[tt][tid] = 0;
            this->send_buffer_offset[tt][tid] = 0;
        } else {
            this->send_buffer_size[tt][tid] -= sz*bw_x*ROT_MSGS;
            this->send_buffer_offset[tt][tid] += sz*bw_x*ROT_MSGS;
        }
    } else { // local party is the receiver
        assert(this->rOT_recv_buffer[tt][tid] != nullptr);
        assert(this->rOT_choice_buffer[tt][tid] != nullptr);
        assert(this->recv_buffer_size[tt][tid] >= sz*bw_x);
        assert(this->choice_buffer_size[tt][tid] == this->recv_buffer_size[tt][tid]);
        emp::block *recv_buffer =
            &(this->rOT_recv_buffer[tt][tid][this->recv_buffer_offset[tt][tid]]);
        bool *choice_buffer =
            &(this->rOT_choice_buffer[tt][tid][this->choice_buffer_offset[tt][tid]]);
        int c = 0;
        for (int32_t k = 0; k < sz; k++) {
            // Compute 1-N rOTs
            // First we compute the choice masks
            rOT_x[k] = 0;
            for (int32_t i = 0; i < bw_x; i++) {
                #ifndef NSC_LFSR__
                    TC bit_i = ((TC(choice_buffer[c]) & TC(1)) << i);
                #else
                    TC bit_i = ((TC(choice_buffer[c]) & TC(1)) << (bw_x-1-i));
                #endif
                rOT_x[k] |= bit_i;
                c++;
            }
            c -= bw_x;
            // Next we compute the msg mask
            if constexpr(//true ||
            #ifndef NSC_LFSR__
                bw_x > 1
            #else
                true
            #endif
            ) {
                emp::block hash_in = recv_buffer[c];
                c++;
                for (int32_t j = 1; j < bw_x; j++) {
                    #ifndef NSC_LFSR__
                        hash_in ^= recv_buffer[c];
                    #else
                        hash_in = nsc::lfsr16_step_add(hash_in, recv_buffer[c]);
                    #endif
                    c++;
                }
                nsc::gid_add(gid, (uint64_t)rOT_x[k]);
                mitccrh->renew_ks(gid);
                mitccrh->template hash_cir<1,1>(&hash_in);
                // Cast pointers as 'char*' to satisfy strict aliasing.
                memcpy((char*)&(rOT_y[k]), (char*)&hash_in, sizeof(T));
                rOT_y[k] &= mask_y;
                nsc::gid_add(gid, (uint64_t)(N - rOT_x[k]));
            } else {
                #ifndef NSC_LFSR__
                    memcpy((char*)&(rOT_y[k]), (char*)&(recv_buffer[c]), sizeof(T));
                    rOT_y[k] &= mask_y;
                    c++;
                #endif
            }
        }
        if (this->recv_buffer_size[tt][tid] == sz*bw_x) {
            delete[] this->rOT_recv_buffer[tt][tid];
            delete[] this->rOT_choice_buffer[tt][tid];
            this->rOT_recv_buffer[tt][tid] = nullptr;
            this->rOT_choice_buffer[tt][tid] = nullptr;
            this->recv_buffer_size[tt][tid] = 0;
            this->recv_buffer_offset[tt][tid] = 0;
            this->choice_buffer_size[tt][tid] = 0;
            this->choice_buffer_offset[tt][tid] = 0;
        } else {
            this->recv_buffer_size[tt][tid] -= sz*bw_x;
            this->recv_buffer_offset[tt][tid] += sz*bw_x;
            this->choice_buffer_size[tt][tid] -= sz*bw_x;
            this->choice_buffer_offset[tt][tid] += sz*bw_x;
        }
    }
    mitccrh->gid = gid;
}

template <typename T, typename TC>
void NSCtool::get_rOT_masks(int tt, int tid, T **rOT_spec, TC *rOT_x, T *rOT_y, int32_t sz,
    int32_t bw_x, int32_t bw_y) {
    static_assert(sizeof(TC) * 8 >= 8);
    assert(bw_x <= sizeof(TC) * 8);
    if (bw_x == 1) {
        get_rOT_masks<1>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 2) {
        get_rOT_masks<2>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 3) {
        get_rOT_masks<3>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 4) {
        get_rOT_masks<4>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 5) {
        get_rOT_masks<5>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 6) {
        get_rOT_masks<6>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 7) {
        get_rOT_masks<7>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else if (bw_x == 8) {
        get_rOT_masks<8>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    // } else if (bw_x == 9) {
    //     if constexpr(sizeof(TC) * 8 >= 9)
    //         get_rOT_masks<9>(tt, tid, rOT_spec, rOT_x, rOT_y, sz, bw_y);
    } else {
        // This should never happen
        throw;
    }
}

template <typename T>
void NSCtool::pack_and_send(IOPack *io, T *data, int32_t sz, int32_t n_bits,
    bool variable_bitwidth, const int32_t *n_bit_arr) {
    // For variable bitwidth vectors ('variable_bitwidth' is 'true') the var 'n_bits' is the
    // max. of the elements in 'n_bit_arr'. Also, 'n_bit_arr' has 'sz' elements.
    assert(0 < sz);
    int32_t T_bits = sizeof(T)*8;
    assert(0 < n_bits && n_bits <= T_bits);
    if (!variable_bitwidth && n_bits == T_bits) {
        io->send_data(data, sz * sizeof(T));
        return;
    }

    int32_t total_bits = 0;
    if (variable_bitwidth) {
        for (int k = 0; k < sz; k++) {
            total_bits += n_bit_arr[k];
        }
    } else {
        total_bits = sz * n_bits;
    }
    int32_t rem = total_bits % T_bits;
    int32_t packed_sz = total_bits / T_bits;
    packed_sz += (rem > 0) ? 1 : 0;
    T *packed_data = new T[packed_sz];

    if (!variable_bitwidth) n_bit_arr = &n_bits;
    T data_mask, val;
    int i = 0, j = 0, val_bits = 0, packed_val_bits = 0, store_bits = 0;
    int k = 0, k_step = variable_bitwidth ? 1 : 0;
    int32_t n_bit_k;
    while ((i < sz) || val_bits > 0) {
        if (val_bits == 0) {
            n_bit_k = n_bit_arr[k];
            data_mask = (n_bit_k == T_bits ? -1 : ((T(1) << n_bit_k) - 1));
            val = data[i] & data_mask;
            val_bits = n_bit_k;
            i++;
            k += k_step;
        }
        if (packed_val_bits == 0) { // this case initializes 'packed_data[j]'
            packed_data[j] = val;
            packed_val_bits = val_bits;
            val_bits = 0;
        } else if (val_bits > 0) {
            store_bits = (packed_val_bits + val_bits > T_bits) ?
                (T_bits - packed_val_bits) : val_bits;
            packed_data[j] |= (val << packed_val_bits);
            packed_val_bits += store_bits;
            val >>= store_bits;
            val_bits -= store_bits;
        }
        if (packed_val_bits == T_bits) {packed_val_bits = 0; j++;}
    }
    io->send_data(packed_data, packed_sz * sizeof(T));
    delete[] packed_data;
}

template <typename T>
void NSCtool::recv_and_unpack(IOPack *io, T *data, int32_t sz, int32_t n_bits,
    bool variable_bitwidth, const int32_t *n_bit_arr) {
    // For variable bitwidth vectors ('variable_bitwidth' is 'true') the var 'n_bits' is the
    // max. of the elements in 'n_bit_arr'. Also, 'n_bit_arr' has 'sz' elements.
    assert(0 < sz);
    int32_t T_bits = sizeof(T)*8;
    assert(0 < n_bits && n_bits <= T_bits);
    if (!variable_bitwidth && n_bits == T_bits) {
        io->recv_data(data, sz * sizeof(T));
        return;
    }

    int32_t total_bits = 0;
    if (variable_bitwidth) {
        for (int k = 0; k < sz; k++) {
            total_bits += n_bit_arr[k];
        }
    } else {
        total_bits = sz * n_bits;
    }
    int32_t rem = total_bits % T_bits;
    int32_t packed_sz = total_bits / T_bits;
    packed_sz += (rem > 0) ? 1 : 0;
    T *packed_data = new T[packed_sz];
    io->recv_data(packed_data, packed_sz * sizeof(T));

    if (!variable_bitwidth) n_bit_arr = &n_bits;
    T data_mask;
    int i = 0, j = 0, val_bits = 0, packed_val_bits = 0, store_bits = 0;
    int k = 0, k_step = variable_bitwidth ? 1 : 0;
    int32_t n_bit_k = n_bit_arr[k];
    while (i < sz) {
        store_bits = (packed_val_bits + (n_bit_k - val_bits) > T_bits) ?
            (T_bits - packed_val_bits) : (n_bit_k - val_bits);
        data_mask = (store_bits == T_bits) ? -1 : ((T(1) << store_bits) - 1);
        if (val_bits == 0) { // this case initializes 'data[i]'
            data[i] = (packed_data[j] >> packed_val_bits) & data_mask;
        } else {
            data[i] |= ((packed_data[j] >> packed_val_bits) & data_mask) << val_bits;
        }
        packed_val_bits += store_bits;
        val_bits += store_bits;
        if (val_bits == n_bit_k) {val_bits = 0; i++; k+=k_step; n_bit_k = n_bit_arr[k];}
        if (packed_val_bits == T_bits) {packed_val_bits = 0; j++;}
    }
    delete[] packed_data;
}

#ifdef SECFLOAT_OT_PACK__
template <typename T, typename TC>
void NSCtool::do_OT(int tt, int tid, T **spec, TC *x, T *y, int32_t sz, int32_t bw_x,
    int32_t bw_y) {
    SecFloatOTPack* otpack = this->otpack[tt][tid];
    if (otpack->party == ALICE) {
        assert(x == nullptr);
        assert(y == nullptr);
    } else {
        assert(spec == nullptr);
    }
    assert(1 <= bw_x && bw_x <= 8);
    int32_t T_size = sizeof(T) * 8;
    int32_t TC_size = sizeof(TC) * 8;
    assert(bw_x <= TC_size);
    assert(bw_y <= T_size && T_size <= 64);

    TC mask_x = (bw_x == TC_size ? -TC(1) : ((TC(1) << bw_x) - 1));
    // T mask_y = (bw_y == T_size ? -1 : ((T(1) << bw_y) - 1));
    uint64_t N = 1 << bw_x;

    if (otpack->party == sci::ALICE) {
        if (bw_x == 1) {
            otpack->iknp->send(spec, sz, bw_y);
        } else {
            otpack->kkot[bw_x - 1]->send(spec, sz, bw_y);
        }
    } else {
        uint8_t *choice = new uint8_t[sz];
        for (int i = 0; i < sz; i++) {
            choice[i] = x[i] & mask_x;
        }
        if (bw_x == 1) {
            otpack->iknp->recv(y, choice, sz, bw_y);
        } else {
            otpack->kkot[bw_x - 1]->recv(y, choice, sz, bw_y);
        }

        delete[] choice;
    }

    // KKOT takes two rounds
    this->rounds[tt][tid] += 2; // no other thread should be editing this entry
    if (tt == 0 && tid == 0) this->rounds_total += 2;
}
#endif

template <typename T, typename TC>
void NSCtool::fast_OT(int tt, int tid, T **spec, TC *x, T *y, uint64_t sz, int32_t bw_x,
    int32_t bw_y, bool variable_bitwidth, const int32_t *bw_y_arr, bool do_COT) {
    // For variable bitwidth vectors ('variable_bitwidth' is 'true') the var 'bw_y' is the max.
    // of the elements in 'bw_y_arr'. Also, 'bw_y_arr' has 'sz' elements.
    // WARN: for COT the indices of 'spec' are flipped!!! For normal OT 'spec' is an
    // [sz][1 << bw_x] array, bur for COT 'spec' must be an [1][sz] array!!!
    // assert(tt == 0 || tt == 1);
    IOPack *fp_op = this->iopack[tt][tid];
    if (this->is_sender[tt][tid]) {
        assert(x == nullptr);
        if (!do_COT) assert(y == nullptr);
    } else {
        assert(spec == nullptr);
    }
    assert(!do_COT || bw_x == 1);
    assert(1 <= bw_x && bw_x <= nsc::OT_BW_X);
    assert(bw_x <= 8*sizeof(TC));
    assert(bw_y <= 8*sizeof(T));

    #ifdef SECFLOAT_OT_PACK__
        do_OT<T,TC>(tt, tid, spec, x, y, sz, bw_x, bw_y);
        return;
    #endif

    // There should always be rOTs available at this step
    assert(!(this->is_sender[tt][tid] && this->rOT_send_buffer[tid] == nullptr));
    assert(!((!this->is_sender[tt][tid]) &&
        (this->rOT_recv_buffer[tid] == nullptr || this->rOT_choice_buffer[tid] == nullptr)));

    uint64_t N = (1 << bw_x);
    TC mask_x = ((bw_x == (sizeof(TC) * 8)) ? -1 : ((TC(1) << bw_x) - 1));
    T mask_y = ((bw_y == (sizeof(T) * 8)) ? -1 : ((T(1) << bw_y) - 1));

    // Compute bitwidth of OT msgs if variable bitwidth is specified.
    // TODO: modify packing/unpacking functions to use 'bw_y_arr' instead.
    // TODO: make 'bw_y_arr' and related vars of type uint8_t instead.
    int32_t *spec_masked_bitwidth_ptr = nullptr;
    if (variable_bitwidth && !do_COT) {
        spec_masked_bitwidth_ptr = new int32_t[sz*N];
        uint64_t iN = 0;
        for (uint64_t i = 0; i < sz; i++) {
            for (uint64_t j = 0; j < N; j++) {
                spec_masked_bitwidth_ptr[iN + j] = bw_y_arr[i];
            }
            iN += N;
        }
    }
    const int32_t *spec_masked_bitwidth = (variable_bitwidth && !do_COT) ?
        spec_masked_bitwidth_ptr : (variable_bitwidth ? bw_y_arr : nullptr);

    // Compute the desired OT using random precomputed OTs
    if (this->is_sender[tt][tid]) { // local party is the sender
        // Compute rOT masks
        T **rOT_masks;
        rOT_masks = new T *[sz];
        for (uint64_t i = 0; i < sz; i++) {
            rOT_masks[i] = new T[N];
        }
        get_rOT_masks<T,TC>(tt, tid, rOT_masks, nullptr, nullptr, sz, bw_x, bw_y);
        // Get random shift from receiver
        TC *shift = new TC[sz];
        recv_and_unpack(fp_op, shift, sz, bw_x);

        if (!do_COT) {
            // Send the msgs XOR-ed with the index-shifted masks
            T *spec_masked = new T[sz*N];
            uint64_t iN = 0;
            for (uint64_t i = 0; i < sz; i++) {
                for (uint64_t j = 0; j < N; j++) {
                    TC k = TC(j) ^ shift[i];
                    spec_masked[iN + j] = (spec[i][j] ^ rOT_masks[i][k]) & mask_y;
                }
                iN += N;
            }
            pack_and_send(fp_op, spec_masked, sz*N, bw_y, variable_bitwidth,
                spec_masked_bitwidth);
            delete[] spec_masked;
        } else {
            // WARN: We assume the COT is to be done over additive shares
            T *spec_masked = new T[sz];
            for (uint64_t i = 0; i < sz; i++) {
                // WARN: for COT the indices of 'spec' are flipped!
                spec_masked[i] = (spec[0][i] + rOT_masks[i][0] + rOT_masks[i][1]) & mask_y;
            }
            pack_and_send(fp_op, spec_masked, sz, bw_y, variable_bitwidth,
                spec_masked_bitwidth);
            for (uint64_t i = 0; i < sz; i++) {
                y[i] = (-rOT_masks[i][shift[i]]) & mask_y;
            }
            delete[] spec_masked;
        }

        // Delete vars to free memory
        for (uint64_t i = 0; i < sz; i++) {
            delete[] rOT_masks[i];
        }
        delete[] rOT_masks;
        delete[] shift;
    } else { // local party is the receiver
        T *rOT_mask = new T[sz];
        TC *rOT_choice = new TC[sz];
        // Compute rOT choice and corresponding mask
        get_rOT_masks<T,TC>(tt, tid, nullptr, rOT_choice, rOT_mask, sz, bw_x, bw_y);
        // Compute random shift as the XOR of the input and the rOT choice. Then send the
        // shift to the other party.
        TC *shift = new TC[sz];
        for (uint64_t i = 0; i < sz; i++) {
            shift[i] = (x[i] ^ rOT_choice[i]) & mask_x;
        }
        pack_and_send(fp_op, shift, sz, bw_x);

        if (!do_COT) {
            // Get masked msgs and reveal the selected message
            T *spec_masked = new T[sz*N];
            recv_and_unpack(fp_op, spec_masked, sz*N, bw_y, variable_bitwidth,
                spec_masked_bitwidth);
            uint64_t iN = 0;
            for (uint64_t i = 0; i < sz; i++) {
                y[i] = spec_masked[iN + (x[i] & mask_x)] ^ rOT_mask[i];
                iN += N;
            }
            delete[] spec_masked;
        } else {
            // WARN: We assume the COT is to be done over additive shares
            T *spec_masked = new T[sz];
            recv_and_unpack(fp_op, spec_masked, sz, bw_y, variable_bitwidth,
                spec_masked_bitwidth);
            for (uint64_t i = 0; i < sz; i++) {
                y[i] = (x[i] & 1) ? ((spec_masked[i] - rOT_mask[i]) & mask_y) : rOT_mask[i];
            }
            delete[] spec_masked;
        }

        // Delete vars to free memory
        delete[] rOT_mask;
        delete[] rOT_choice;
        delete[] shift;
    }
    if (variable_bitwidth && !do_COT) delete[] spec_masked_bitwidth_ptr;

    // OT with random masks from the rOT buffer takes one round
    this->rounds[tt][tid]++; // no other thread should be editing this entry
    if (tt == 0 && tid == 0) this->rounds_total++;
}

template <typename T>
std::vector<T> NSCtool::do_COT(int tt, int tid, std::vector<T> *spec_vec, uint8_t *x,
    int x_size, uint8_t ret_bits, bool variable_bitwidth, const int32_t *bw_y_arr) {
    static_assert(sizeof(T) <= sizeof(uint64_t));
    #ifdef SECFLOAT_OT_PACK__
        SecFloatOTPack* otpack = this->otpack[tt][tid];
        std::vector<T> ret(x_size);
        uint64_t *ret_ptr = nullptr;
        constexpr bool need_int64 = !std::is_same_v<T, uint64_t>;
        if constexpr(need_int64) {
            ret_ptr = new uint64_t[x_size];
        } else {
            ret_ptr = ret.data();
        }
        if (otpack->party == sci::ALICE) {
            assert(spec_vec != nullptr);
            uint64_t *spec_ptr = nullptr;
            if constexpr(need_int64) {
                spec_ptr = new uint64_t[x_size];
                for (int i = 0; i < x_size; i++) spec_ptr[i] = (*spec_vec)[i];
            } else {
                spec_ptr = (*spec_vec).data();
            }
            otpack->iknp->send_cot(ret_ptr, spec_ptr, x_size, ret_bits);
            if constexpr(need_int64) delete[] spec_ptr;
            uint64_t ret_mask = (ret_bits == 8*sizeof(uint64_t)) ? -uint64_t(1) :
                ((uint64_t(1) << ret_bits) - uint64_t(1));
            for (int i = 0; i < x_size; i++) {
                ret_ptr[i] *= -1;
                ret_ptr[i] &= ret_mask;
            }
        } else {
            assert(x != nullptr);
            otpack->iknp->recv_cot(ret_ptr, (bool *)x, x_size, ret_bits);
        }
        this->rounds[tt][tid]+=2; // no other thread should be editing this entry
        if (tt == 0 && tid == 0) this->rounds_total += 2;
        if constexpr(need_int64) {
            for (int i = 0; i < x_size; i++) ret[i] = ret_ptr[i];
            delete[] ret_ptr;
        }
        return std::move(ret);
    #else
        // std::vector<std::vector<T>> spec_vec_full(2);
        // std::vector<std::vector<T>> *spec_ptr0 = nullptr;
        // if (spec_vec != nullptr) {
        //     spec_vec_full[0] = std::vector<T>(x_size, 0);
        //     spec_vec_full[1] = *spec_vec;
        //     spec_ptr0 = &spec_vec_full;
        // }
        // return std::move(bit_half_filter(this, tt, tid, spec_ptr0, x, x_size, 1, ret_bits,
        //     false, 0, 0
        //     , variable_bitwidth, bw_y_arr // variable bitwidth filtering
        //     ));
        T **spec_ptr = nullptr;
        std::vector<T> ret(x_size);
        if (spec_vec != nullptr) {
            spec_ptr = new T *[1];
            spec_ptr[0] = (*spec_vec).data();
        }
        this->fast_OT(tt, tid, spec_ptr, x, ret.data(), x_size, 1, ret_bits, variable_bitwidth,
            bw_y_arr, true);
        if (spec_vec != nullptr) delete[] spec_ptr;
        return std::move(ret);
    #endif
}

// To avoid linkage failure
template void NSCtool::fast_OT(int tt, int tid, uint64_t **spec, uint8_t *x, uint64_t *y,
    uint64_t sz, int32_t bw_x, int32_t bw_y, bool variable_bitwidth, const int32_t *bw_y_arr,
    bool do_COT);
template void NSCtool::fast_OT(int tt, int tid, uint64_t **spec, uint64_t *x, uint64_t *y,
    uint64_t sz, int32_t bw_x, int32_t bw_y, bool variable_bitwidth, const int32_t *bw_y_arr,
    bool do_COT);
template void NSCtool::fast_OT(int tt, int tid, uint8_t **spec, uint8_t *x, uint8_t *y,
    uint64_t sz, int32_t bw_x, int32_t bw_y, bool variable_bitwidth, const int32_t *bw_y_arr,
    bool do_COT);
template std::vector<uint64_t> NSCtool::do_COT(int tt, int tid,
    std::vector<uint64_t> *spec_vec, uint8_t *x, int x_size, uint8_t ret_bits,
    bool variable_bitwidth, const int32_t *bw_y_arr);
template std::vector<uint8_t> NSCtool::do_COT(int tt, int tid,
    std::vector<uint8_t> *spec_vec, uint8_t *x, int x_size, uint8_t ret_bits,
    bool variable_bitwidth, const int32_t *bw_y_arr);