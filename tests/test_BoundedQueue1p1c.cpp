// Compile: g++ -std=c++11 -pthread -O2 -Wall -Wextra test_BoundedQueue1p1c.cpp -o test_bq1p1c
// Run:     ./test_bq1p1c

#include "BoundedQueue1p1c_impl.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#define CHECK(cond) do {                                                   \
    if (!(cond)) {                                                         \
        std::fprintf(stderr, "FAIL: %s (line %d)\n", #cond, __LINE__);     \
        std::exit(1);                                                      \
    }                                                                      \
} while (0)

#define RUN(test) do { std::printf("[ RUN  ] %s\n", #test); test();        \
    std::printf("[  OK  ] %s\n", #test); } while (0)

// ---- 1. Single-threaded basics ---------------------------------------------

static void test_size_empty() {
    BoundedQueue1p1c q(4);
    CHECK(q.size() == 0);
    int v = -1;
    CHECK(q.pop(v) == false);   // empty -> false
    CHECK(v == -1);              // val unchanged on failure
}

static void test_push_then_pop_single() {
    BoundedQueue1p1c q(4);
    CHECK(q.push(42) == true);
    CHECK(q.size() == 1);
    int v = 0;
    CHECK(q.pop(v) == true);
    CHECK(v == 42);
    CHECK(q.size() == 0);
}

static void test_fifo_order() {
    BoundedQueue1p1c q(8);
    for (int i = 0; i < 8; ++i) CHECK(q.push(i) == true);
    CHECK(q.size() == 8);
    for (int i = 0; i < 8; ++i) {
        int v = -1;
        CHECK(q.pop(v) == true);
        CHECK(v == i);
    }
    CHECK(q.size() == 0);
}

static void test_full_returns_false() {
    BoundedQueue1p1c q(3);
    CHECK(q.push(1) == true);
    CHECK(q.push(2) == true);
    CHECK(q.push(3) == true);
    CHECK(q.size() == 3);
    CHECK(q.push(4) == false);   // full
    CHECK(q.size() == 3);         // unchanged

    int v = 0;
    CHECK(q.pop(v) == true);
    CHECK(v == 1);
    CHECK(q.push(4) == true);     // now has space
    CHECK(q.pop(v) == true); CHECK(v == 2);
    CHECK(q.pop(v) == true); CHECK(v == 3);
    CHECK(q.pop(v) == true); CHECK(v == 4);
    CHECK(q.pop(v) == false);     // empty again
}

static void test_empty_returns_false() {
    BoundedQueue1p1c q(2);
    int v = 999;
    CHECK(q.pop(v) == false);
    CHECK(v == 999);   // unchanged
    q.push(7);
    CHECK(q.pop(v) == true);
    CHECK(v == 7);
    CHECK(q.pop(v) == false);
}

static void test_wraparound() {
    // Many push/pop cycles so head/tail cross the buffer end repeatedly.
    BoundedQueue1p1c q(3);
    int v = 0;
    for (int round = 0; round < 100; ++round) {
        CHECK(q.push(round * 3 + 0) == true);
        CHECK(q.push(round * 3 + 1) == true);
        CHECK(q.pop(v) == true); CHECK(v == round * 3 + 0);
        CHECK(q.push(round * 3 + 2) == true);
        CHECK(q.pop(v) == true); CHECK(v == round * 3 + 1);
        CHECK(q.pop(v) == true); CHECK(v == round * 3 + 2);
        CHECK(q.size() == 0);
    }
}

static void test_fill_to_capacity_then_drain() {
    const int N = 100;
    BoundedQueue1p1c q(N);
    for (int i = 0; i < N; ++i) CHECK(q.push(i * 7) == true);
    CHECK(q.size() == N);
    CHECK(q.push(0) == false);   // full
    int v = 0;
    for (int i = 0; i < N; ++i) {
        CHECK(q.pop(v) == true);
        CHECK(v == i * 7);
    }
    CHECK(q.size() == 0);
    CHECK(q.pop(v) == false);
}

// ---- 2. Concurrency: SPSC ---------------------------------------------------

// Producer pushes 0..N-1 (busy-spinning on full); consumer pops N items
// (busy-spinning on empty). Order and exact value coverage must hold.
static void test_spsc_no_loss_or_dup() {
    const int N = 200000;
    BoundedQueue1p1c q(64);

    std::vector<int> received;
    received.reserve(N);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            while (!q.push(i)) {
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) {
                std::this_thread::yield();
            }
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(q.size() == 0);
}

// Capacity=1 to maximize the back-and-forth between push-full and pop-empty.
static void test_spsc_cap1_stress() {
    const int N = 100000;
    BoundedQueue1p1c q(1);

    std::atomic<long long> sum(0);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            while (!q.push(i)) std::this_thread::yield();
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) std::this_thread::yield();
            CHECK(v == i);                // must be FIFO
            sum.fetch_add(v);
        }
    });

    producer.join();
    consumer.join();

    long long expected = (long long)N * (N - 1) / 2;
    CHECK(sum.load() == expected);
    CHECK(q.size() == 0);
}

// Producer faster than consumer: queue stays mostly full -> push() returns
// false often, exercising the full-detection path.
static void test_producer_faster() {
    const int N = 50000;
    BoundedQueue1p1c q(8);
    std::vector<int> received;
    received.reserve(N);

    std::atomic<int> push_failures(0);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            while (!q.push(i)) {
                push_failures.fetch_add(1, std::memory_order_relaxed);
                std::this_thread::yield();
            }
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) {
                // simulate slow consumer
                std::this_thread::sleep_for(std::chrono::microseconds(1));
            }
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(push_failures.load() > 0);   // confirm full-path actually exercised
}

// Consumer faster than producer: queue stays mostly empty -> pop() returns
// false often, exercising the empty-detection path.
static void test_consumer_faster() {
    const int N = 50000;
    BoundedQueue1p1c q(8);
    std::vector<int> received;
    received.reserve(N);

    std::atomic<int> pop_failures(0);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            while (!q.push(i)) std::this_thread::yield();
            // simulate slow producer
            if ((i & 0xFF) == 0)
                std::this_thread::sleep_for(std::chrono::microseconds(1));
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) {
                pop_failures.fetch_add(1, std::memory_order_relaxed);
            }
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(pop_failures.load() > 0);
}

// size() observed concurrently from a third thread should always be in
// the legal range [0, capacity].
static void test_size_bounds_under_load() {
    const int CAP = 16;
    const int N = 50000;
    BoundedQueue1p1c q(CAP);
    std::atomic<bool> stop(false);

    std::thread observer([&] {
        while (!stop.load()) {
            int s = q.size();
            CHECK(s >= 0);
            CHECK(s <= CAP);
        }
    });

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            while (!q.push(i)) std::this_thread::yield();
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) std::this_thread::yield();
            CHECK(v == i);
        }
    });

    producer.join();
    consumer.join();
    stop.store(true);
    observer.join();
    CHECK(q.size() == 0);
}

// ---- 3. Independent instances ---------------------------------------------

static void test_independent_instances() {
    BoundedQueue1p1c a(2), b(2);
    CHECK(a.push(1) == true);
    CHECK(a.size() == 1);
    CHECK(b.size() == 0);
    CHECK(b.push(99) == true);
    int v = 0;
    CHECK(a.pop(v) == true); CHECK(v == 1);
    CHECK(b.pop(v) == true); CHECK(v == 99);
    CHECK(a.pop(v) == false);
    CHECK(b.pop(v) == false);
}

int main() {
    RUN(test_size_empty);
    RUN(test_push_then_pop_single);
    RUN(test_fifo_order);
    RUN(test_full_returns_false);
    RUN(test_empty_returns_false);
    RUN(test_wraparound);
    RUN(test_fill_to_capacity_then_drain);

    RUN(test_spsc_no_loss_or_dup);
    RUN(test_spsc_cap1_stress);
    RUN(test_producer_faster);
    RUN(test_consumer_faster);
    RUN(test_size_bounds_under_load);

    RUN(test_independent_instances);

    std::printf("\nAll tests passed.\n");
    return 0;
}
