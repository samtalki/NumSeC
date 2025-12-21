/*
Authors: Mayank Rathee, Deevashwer Rathee
Modified by Daniel J. Turizo Arteaga
Copyright:
Original Work Copyright (c) 2020 Microsoft Research
Modified Work Copyright (c) 2025 Daniel J. Turizo Arteaga
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#ifndef SECFLOAT_OT_PACK__
#define SECFLOAT_OT_PACK__
#include "split-kkot.h"
#include "split-iknp.h"
#include "net_io_channel.h"

namespace nsc {
class SecFloatOTPack {
public:
  sci::SplitKKOT<sci::NetIO> *kkot[8];
  sci::SplitIKNP<sci::NetIO> *iknp;

  sci::NetIO *io;
  int party;
  bool do_setup = false;

  SecFloatOTPack(sci::NetIO *io_, int party_, bool do_setup_ = true) {
    this->party = party_;
    this->do_setup = do_setup_;
    this->io = io_;

    for (int i = 0; i < 8; i++) {
      kkot[i] = new sci::SplitKKOT<sci::NetIO>(this->party, this->io, 1 << (i + 1));
    }

    iknp = new sci::SplitIKNP<sci::NetIO>(this->party, this->io);

    if (do_setup) {
      SetupBaseOTs();
    }
  }

  ~SecFloatOTPack() {
    for (int i = 0; i < 8; i++)
      delete kkot[i];
    delete iknp;
  }

  void SetupBaseOTs();
};
} // namespace nsc
#endif // SECFLOAT_OT_PACK__