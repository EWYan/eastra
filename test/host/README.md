# eastra host-side tests

Host-compiled unit tests for the eastra kernel utilities and
subsystems. Each test binary links a small subset of the real project
sources and exercises them through their public headers.

## Prerequisites

- CMake >= 3.13
- A host C compiler (gcc/clang)
- `make` (or any generator CMake supports)

## Build

```sh
cd test
mkdir -p build && cd build
cmake ..
make
```

## Run

Run all tests via CTest:

```sh
ctest --output-on-failure
```

Or run a specific test binary directly:

```sh
./test_string
./test_heap
./test_ringbuf
./test_thread
```

## Available tests

| Binary          | Covers                                             |
|-----------------|----------------------------------------------------|
| `test_string`   | `lib/libc/eas` mem*/str* implementations           |
| `test_heap`     | `lib/heap` segregated-fit allocator                |
| `test_ringbuf`  | `lib/utils/ringbuf` ring buffer                    |
| `test_mlist`    | `include/eas/mlist.h` doubly-linked list           |
| `test_dlist`    | `include/eas/dlist.h` slim doubly-linked list      |
| `test_slist`    | `include/eas/slist.h` singly-linked list           |
| `test_thread`   | `kernel/sched` + `kernel/thread` sleep/priority    |
| `test_sem`      | `kernel/sem` semaphore init/take/give/wake         |

## Clean

```sh
rm -rf build
```
