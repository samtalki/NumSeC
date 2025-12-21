# Numerical Secure Computations (NumSeC)
NumSeC is a C++17 library implementing floating point arithmetic in the framework of secure multi-party computation (MPC). The library works in a two-party setting and provides semi-honest security (thanks to [@samtalki](https://github.com/samtalki) for suggesting the library name).

## Supported OSs
 - Linux

## Required Packages
 - g++ (version >= 11)
 - cmake (version >= 3.3.2)
 - OpenSSL
 - [emp-toolkit/emp-tool](https://github.com/emp-toolkit/emp-tool)
 - [emp-toolkit/emp-ot](https://github.com/emp-toolkit/emp-ot)

## Compilation

To compile the library just run the bash script `compile-linux.sh` at the parent folder:

```
./compile-linux.sh
```

On successful compilation, the test binaries will be created in `build/bin/`. The libraries will be created in `build/lib/`.

## Running Unit Tests

To execute the unit tests just run the bash script `unit-tests-linux.sh` at the parent folder:

```
./unit-tests-linux.sh
```

# Acknowledgements

This library includes code from the following external repositories:

 - [emp-toolkit/emp-tool](https://github.com/emp-toolkit/emp-tool) for cryptographic tools and network I/O.
 - [emp-toolkit/emp-ot](https://github.com/emp-toolkit/emp-ot) for implementation of the [Ferret](https://eprint.iacr.org/2020/924) protocol for random correlated OT.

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
