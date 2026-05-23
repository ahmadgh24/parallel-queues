# Concurrent Queues & Connection Pool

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
├── benchmarks/           # microbenchmarks
│   ├── bench.h
│   ├── bench_BoundedQueue.cpp
│   ├── bench_BoundedQueue1p1c.cpp
│   ├── bench_UnboundedQueue1p1c.cpp
│   └── bench_ConnectionPool.cpp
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

## Benchmarks

A small microbenchmark harness (`benchmarks/bench.h`) measures throughput
(ops/sec) and latency (ns/op) for each component under single-threaded,
producer/consumer, and contended workloads.

```sh
make benchmarks   # build bench binaries into bin/
make bench        # build, then run every benchmark in sequence
```

Or run individually:

```sh
./bin/bench_bq
./bin/bench_bq1p1c
./bin/bench_uq1p1c
./bin/bench_cp
```

Each benchmark binary prints a table per component. `ops` counts both push and
pop sides (so a 1M producer + 1M consumer run reports 2M ops); ConnectionPool
counts each borrow+release as one op.

### Results

Reference run on Apple M4 Pro (macOS, `clang++ -O2 -std=c++14 -pthread`):

**BoundedQueue (mutex + condition variables, MPMC)**

| Scenario                              |        ops |    time |        ops/s | ns/op |
| ------------------------------------- | ---------: | ------: | -----------: | ----: |
| single-thread push+pop (cap=1024)     |  2,000,000 | 0.018 s |  113,653,851 |   8.8 |
| 1 producer / 1 consumer (cap=1024)    |  2,000,000 | 0.029 s |   67,895,577 |  14.7 |
| 2p/2c (cap=1024)                      |  1,000,000 | 0.028 s |   36,203,082 |  27.6 |
| 4p/4c (cap=1024)                      |  1,000,000 | 0.037 s |   27,266,840 |  36.7 |
| 4p/4c (cap=64)                        |  1,000,000 | 0.263 s |    3,798,862 | 263.2 |

**BoundedQueue1p1c (lock-free, SPSC)**

| Scenario                              |        ops |    time |        ops/s | ns/op |
| ------------------------------------- | ---------: | ------: | -----------: | ----: |
| single-thread push+pop (cap=1024)     | 10,000,000 | 0.032 s |  308,175,508 |   3.2 |
| 1 producer / 1 consumer (cap=1024)    | 10,000,000 | 0.032 s |  317,005,771 |   3.2 |
| 1 producer / 1 consumer (cap=64)      | 10,000,000 | 0.028 s |  359,386,352 |   2.8 |
| 1 producer / 1 consumer (cap=8)       | 10,000,000 | 0.049 s |  204,043,984 |   4.9 |

**UnboundedQueue1p1c (lock-free linked list, SPSC)**

| Scenario                |        ops |    time |        ops/s | ns/op |
| ----------------------- | ---------: | ------: | -----------: | ----: |
| single-thread push+pop  |  4,000,000 | 0.028 s |  142,774,711 |   7.0 |
| 1 producer / 1 consumer |  4,000,000 | 0.105 s |   38,135,386 |  26.2 |
| 1 producer / 1 consumer | 10,000,000 | 0.252 s |   39,688,052 |  25.2 |

**ConnectionPool (mutex + condition variable)**

| Scenario                              |     ops |    time |       ops/s |  ns/op |
| ------------------------------------- | ------: | ------: | ----------: | -----: |
| single-thread borrow+release (pool=8) | 500,000 | 0.015 s |  33,889,786 |   29.5 |
| 2 threads (pool=8)                    | 200,000 | 0.033 s |   5,987,531 |  167.0 |
| 4 threads (pool=8)                    | 200,000 | 0.086 s |   2,330,670 |  429.1 |
| 8 threads (pool=8)                    | 200,000 | 0.078 s |   2,555,441 |  391.3 |
| 8 threads (pool=4)                    | 200,000 | 0.238 s |     839,926 | 1190.6 |

Takeaways:

- The lock-free SPSC `BoundedQueue1p1c` is roughly an order of magnitude
  faster than the mutex-based `BoundedQueue` in the same SPSC scenario
  (~3 ns/op vs ~15 ns/op).
- `BoundedQueue` throughput collapses (~70x) when the queue is small enough
  that producers/consumers actually block on the condition variables.
- `UnboundedQueue1p1c` pays ~25 ns/op for `new`/`delete` on each push/pop,
  which dominates over the atomics.
- `ConnectionPool` scales until every borrower is contending on the pool
  mutex; once `threads > poolSize` it gets bottlenecked on condition-variable
  wakeups.

Numbers will vary by hardware, compiler, and contention — re-run `make bench`
locally for your own machine.
