# string-utils

This repository contains C++20 code for programs that process large strings and integer arrays: headers, data
structures, CMake functions and test helpers. It also contains the third-party libraries that this code uses.

- [include/misc/](include/misc/) contains general helpers:
  - file input and output with `O_DIRECT`, and temporary files
  - random access to the uncompressed bytes of gzip files, BGZF files and AGC archives
  - logging of phases with their time, memory usage and progress, and files with measurements
  - parallel sorting (ips4o and ips2ra)
  - packed integers of 24 to 56 bits, hashing, and helpers for memory and threads
  - a platform layer for Linux, macOS and Windows
  - helpers for command-line tools
- [include/rlbwt/](include/rlbwt/) contains the file format for run-length encoded Burrows-Wheeler transforms (BWTs),
  called the runs file:
  - The file can also contain samples of the suffix array (SA) and of the longest common prefix (LCP) array. There is a
    plain and a compressed format.
  - There are a writer and several readers of this file. The readers read it sequentially, or with random access on the
    disk or in RAM.
  - Further classes provide the text for the construction of a BWT from files, FASTA files and texts in memory. They map
    the bytes of the text to symbols that are not smaller than a given symbol. The runs file stores this map.
- [include/fasta/](include/fasta/) contains classes for FASTA files:
  - They read the sequences of a FASTA file as one text, and they map positions in the file to positions in this text
    and back.
  - They split a FASTA file into its sequences, its header lines and its line layout, and restore the file from these
    parts.
- [include/coding/](include/coding/) contains a binary arithmetic coder with context mixing, and variable-length
  integers.
- [include/data_structures/](include/data_structures/) contains plain and Elias-Fano coded bit vectors with rank and
  select, interleaved bit-aligned vectors, a range minimum query tree and a segmented vector.
- [tests/](tests/) contains helpers for tests with random inputs, including random FASTA files, gzip files and AGC
  archives. It also contains reference implementations of the suffix array, the LCP array and range minimum queries, and
  the tests of the FASTA code and of the input files.
- [external/](external/) contains the third-party libraries as submodules:
  [sdsl-lite](https://github.com/simongog/sdsl-lite), [sux](https://github.com/vigna/sux),
  [malloc_count](https://github.com/ByteHamster-etc/malloc_count), [ips4o](https://github.com/ips4o/ips4o),
  [ips2ra](https://github.com/ips4o/ips2ra), [libsais](https://github.com/IlyaGrebnov/libsais),
  [gtl](https://github.com/greg7mdp/gtl), [emhash](https://github.com/ktprime/emhash),
  [librapidarchive](https://github.com/mxmlnkn/librapidarchive) (with zlib-ng),
  [agc](https://github.com/refresh-bio/agc) (with zstd) and [googletest](https://github.com/google/googletest).

The code builds on Linux with GCC or Clang, on macOS with Apple Clang and on Windows with Clang or MinGW-w64. The file
`src/gzip_index.cpp` is compiled as C++23.

## Build

```shell
git clone https://github.com/LukasNalbach/string-utils.git
cd string-utils
cmake -B build -G Ninja
cmake --build build
```

`cmake` downloads the submodules and applies the patches in [patches/](patches/) to them. The tests
(`build/tests/test-string-utils`) are only built with `-DSTRING_UTILS_BUILD_TESTS=ON`.

### macOS

Apple Clang does not include an OpenMP runtime. Install LLVM's `libomp` and the build tools with
[Homebrew](https://brew.sh):

```shell
brew install libomp cmake ninja
```

The compiler is part of Xcode and of the Command Line Tools, which `xcode-select --install` installs. Version 26 or
later is required.

Then build as described above. CMake finds `libomp` if it was installed with Homebrew (`brew --prefix libomp`) or
MacPorts (`port install libomp`). For any other installation, pass its directory with `-DOpenMP_ROOT=<prefix>` or with
the environment variable `OpenMP_ROOT`. TBB is not needed.

macOS differs from Linux in these points:

- Threads cannot be bound to CPUs. The affinity functions do nothing.
- Files that are opened with `O_DIRECT` on Linux are opened with `F_NOCACHE`.
- The page cache cannot be dropped.
- Transparent huge pages are not used.

If linking fails with `ld: tapi error: malformed file ... unknown architecture`, the Command Line Tools are older than
the newest SDK. In this case, update them. Alternatively, select an older SDK from
`/Library/Developer/CommandLineTools/SDKs/` before running `cmake`, e.g. with
`export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk`.

## Usage in CMake

A project adds string-utils as a submodule under `external/string-utils`. If several projects in one build add it, the
copy added first is used:

```cmake
set(STRING_UTILS_PREFIX MY_PROJECT)  # prefix of the options and environment variables

if(NOT TARGET string_utils)
  if(PROJECT_IS_TOP_LEVEL)
    include("${CMAKE_CURRENT_SOURCE_DIR}/external/string-utils/cmake/settings.cmake")
  endif()
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/external/string-utils" EXCLUDE_FROM_ALL)
endif()

string_utils_add_components(libsais)  # libraries beyond the core

target_link_libraries(<target> PRIVATE string_utils libsais40)
```

The target `string_utils` contains the headers and the libraries they need. The function `string_utils_add_components`
adds further libraries, and only the submodules of these libraries are downloaded:

| Component | Targets |
| --- | --- |
| `sdsl` | `sdsl`, all of sdsl-lite |
| `libsais` | `libsais` and its 40-bit and 48-bit variants `libsais40` and `libsais48` |
| `gtl` | `gtl` |
| `emhash` | `emhash` |
| `tests` | `string_utils_test`: the test helpers with googletest |

## Options and environment variables

The names of the options and environment variables start with a prefix. The top-level project sets the prefix with
`STRING_UTILS_PREFIX` (default: `STRING_UTILS`). With the prefix `MY_PROJECT`, the names are e.g.
`MY_PROJECT_MARCH_NATIVE` and `MY_PROJECT_TMPDIR`.

| Option | Default | Description |
| --- | --- | --- |
| `<prefix>_MARCH_NATIVE` | `ON` | compile for the CPU of this computer (`-march=native`) |
| `<prefix>_MARCH` | empty | the CPU to compile for, if `<prefix>_MARCH_NATIVE` is `OFF` |
| `<prefix>_STATIC_RUNTIME` | `ON` | link the C++ and OpenMP runtime libraries statically (see below) |
| `<prefix>_STATIC_LIBC` | `OFF` | on Linux, also link the C library statically |
| `<prefix>_ENABLE_LTO` | `OFF` | link-time optimization of the executables |
| `<prefix>_USE_CCACHE` | `ON` | use ccache, if it is installed |
| `<prefix>_USE_MALLOC_COUNT` | `ON` | measure the peak memory usage with malloc_count |
| `<prefix>_EXTERN_TEMPLATES` | `ON` | compile the template instantiations once in a library |
| `<prefix>_FAST_TESTS` | `OFF` | compile the tests with `-O0` |

To build programs for other computers, switch `<prefix>_MARCH_NATIVE` off and set `<prefix>_MARCH`, e.g. to `x86-64-v2`
or `x86-64-v3`. Programs for such an x86-64 level check at the start whether the CPU supports this level.

With `<prefix>_STATIC_RUNTIME`, the programs contain the runtime libraries that are installed as static libraries. These
are libstdc++, libgcc, libatomic and the OpenMP runtime on Linux, and libomp on macOS.

| Environment variable | Description |
| --- | --- |
| `<prefix>_TMPDIR` | the directory for temporary files (default: the temporary directory of the system) |
| `<prefix>_TEST_SECONDS` | the maximum time per tested function in seconds (default: 10) |
| `<prefix>_TEST_ITERATIONS` | the maximum number of random inputs per tested function (default: 1000) |
| `<prefix>_TEST_SEED` | the seed of the random inputs |

A failed test prints its seed. Run the test with this seed to repeat its inputs.

## Releases

### Building the files of a release

`scripts/build-release.sh <clone> <name> [<level>...]` builds the files of a release on the current platform. In a
project that uses string-utils, the script is `external/string-utils/scripts/build-release.sh`. It writes these files to
the directory `<project>-release-<name>/` next to the clone:

- one package per x86-64 level (default: `x86-64-v2` and `x86-64-v3`) with the executables from `cli/` of the build
  directory, `README.md`, `LICENSE` and the licenses of the submodules
- an archive of the source code with all submodules, because the source archives of GitHub do not contain the submodules

On Linux, the C library is linked statically into the executables (`<prefix>_STATIC_LIBC`), so the packages for Linux
also contain the license of the C library.

### Automatic releases on GitHub

The workflow [release-project.yml](.github/workflows/release-project.yml) builds, tests and publishes the releases of
the projects. It runs after each commit on the main branch that passes the tests, and it publishes a release with
packages for Linux, Windows and macOS. If a commit changes only the documentation, there is no new release.

## Patches

The changes to a submodule are stored in `patches/<submodule>.patch`, and `cmake` applies them. After you change a file
of a submodule, update its patch with `patches/make-patch.sh <submodule> [<new file>...]`. In a project that uses
string-utils, the script is `external/string-utils/patches/make-patch.sh`.

## License

This project is licensed under the MIT License, see [LICENSE](LICENSE). The libraries in [external/](external/) have
their own licenses (sdsl-lite: GPL-3.0).
