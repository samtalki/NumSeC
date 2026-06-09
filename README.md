# Numerical Secure Computations (NumSeC)
NumSeC is a C++17 library implementing floating point arithmetic in the framework of secure multi-party computation (MPC). The library works in a two-party setting and provides semi-honest security (thanks to [@samtalki](https://github.com/samtalki) for suggesting the library name).

## Supported OSs
 - Linux
 - macOS (Apple Silicon / arm64)

## Required Packages
 - g++ (version >= 11) on Linux, or Apple clang (Xcode Command Line Tools) on macOS
 - cmake (version >= 3.5)
 - OpenSSL (Homebrew `openssl@3` on macOS)
 - [emp-toolkit/emp-tool](https://github.com/emp-toolkit/emp-tool)
 - [emp-toolkit/emp-ot](https://github.com/emp-toolkit/emp-ot)

Build emp-tool and emp-ot from the `0.3.0` tag. Later versions move Ferret to
`ot_extension/` and drop the `emp-ot/ferret/ferret_cot.h` API that NumSeC uses.

## Compilation

### Linux

To compile the library just run the bash script `compile-linux.sh` at the parent folder:

```
./compile-linux.sh
```

### macOS (Apple Silicon)

emp-tool and emp-ot have no macOS package, so build them first and install into a prefix
`compile-macos.sh` can find (here `~/.local`):

```
brew install cmake openssl@3 git
for repo in emp-tool emp-ot; do
  git clone --branch 0.3.0 https://github.com/emp-toolkit/$repo.git
  cmake -S $repo -B $repo/build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$HOME/.local" \
    -DCMAKE_PREFIX_PATH="$(brew --prefix);$HOME/.local" \
    -DOPENSSL_ROOT_DIR="$(brew --prefix openssl@3)"
  cmake --build $repo/build --target install -j
done
```

Then run `./compile-macos.sh`. Set `EMP_PREFIX` if you installed emp somewhere other than `~/.local`.

On successful compilation, the test binaries will be created in `build/bin/`. The libraries will be created in `build/lib/`.

## Running Unit Tests

To execute the unit tests just run the bash script `unit-tests-linux.sh` at the parent folder
(it runs unchanged on macOS):

```
./unit-tests-linux.sh
```

It runs both parties on localhost. Optional positional arguments set the operation, RNG seed,
and batch size; the batch size must be at least 100.

# Acknowledgements

This library includes code from the following external repositories:

 - [emp-toolkit/emp-tool](https://github.com/emp-toolkit/emp-tool) for cryptographic tools and network I/O.
 - [emp-toolkit/emp-ot](https://github.com/emp-toolkit/emp-ot) for implementation of the [Ferret](https://eprint.iacr.org/2020/924) protocol for random correlated OT.
 - [DLTcollab/sse2neon](https://github.com/DLTcollab/sse2neon) (MIT License) for mapping x86 SSE intrinsics to ARM NEON on Apple Silicon.

# License

```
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
```
