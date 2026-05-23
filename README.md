# HW1 — Concurrent Queues & Connection Pool

C++ implementations and tests for:

- **BoundedQueue** — multi-producer / multi-consumer bounded queue (mutex + condition variables)
- **BoundedQueue1p1c** — single-producer / single-consumer bounded queue (lock-free, atomics)
- **UnboundedQueue1p1c** — single-producer / single-consumer unbounded linked-list queue (lock-free)
- **ConnectionPool** — thread-safe connection pool with blocking acquire/release

## Layout

```
.
├── src/                  # headers and header-only implementations
│   ├── BoundedQueue.h            BoundedQueue_impl.h
│   ├── BoundedQueue1p1c.h        BoundedQueue1p1c_impl.h
│   ├── UnboundedQueue1p1c.h      UnboundedQueue1p1c_impl.h
│   └── Connection.h              ConnectionPool_Impl.h
├── tests/                # test drivers
│   ├── test_BoundedQueue.cpp
│   ├── test_BoundedQueue1p1c.cpp
│   ├── test_UnboundedQueue1p1c.cpp
│   └── test_ConnectionPool.cpp
├── Makefile
└── README.md
```

Test binaries are built into `bin/` (gitignored).

## Build

Requires `g++` (or `clang++`) with C++11 and pthreads. The Connection Pool test needs C++14.

```sh
make            # build all four test binaries into bin/
make test       # build, then run every test in sequence
make clean      # remove bin/
```

Build a single target:

```sh
make bin/test_bq        # BoundedQueue
make bin/test_bq1p1c    # BoundedQueue1p1c
make bin/test_uq1p1c    # UnboundedQueue1p1c
make bin/test_cp        # ConnectionPool
```

Override the compiler if needed:

```sh
make CXX=clang++
```

## Run

```sh
./bin/test_bq
./bin/test_bq1p1c
./bin/test_uq1p1c
./bin/test_cp
```

Each binary runs its own self-contained test suite and exits non-zero on failure, so `make test` is sufficient for CI-style verification.
