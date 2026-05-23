// Compile: g++ -std=c++11 -pthread -O2 -Wall -Wextra test_UnboundedQueue1p1c.cpp -o test_uq1p1c
// Run:     ./test_uq1p1c

#include "UnboundedQueue1p1c_impl.h"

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
    UnboundedQueue1p1c q;
    CHECK(q.size() == 0);
    int v = -1;
    CHECK(q.pop(v) == false);   // empty
    CHECK(v == -1);              // val not modified on failure
}

static void test_push_then_pop_single() {
    UnboundedQueue1p1c q;
    q.push(42);
    CHECK(q.size() == 1);
    int v = 0;
    CHECK(q.pop(v) == true);
    CHECK(v == 42);
    CHECK(q.size() == 0);
    CHECK(q.pop(v) == false);   // empty again
}

static void test_fifo_order() {
    UnboundedQueue1p1c q;
    const int N = 1000;
    for (int i = 0; i < N; ++i) q.push(i);
    CHECK(q.size() == N);
    for (int i = 0; i < N; ++i) {
        int v = -1;
        CHECK(q.pop(v) == true);
        CHECK(v == i);
    }
    CHECK(q.size() == 0);
    int v = -1;
    CHECK(q.pop(v) == false);
}

static void test_interleaved_push_pop() {
    UnboundedQueue1p1c q;
    int v = 0;

    q.push(1); q.push(2);
    CHECK(q.pop(v) == true); CHECK(v == 1);
    q.push(3);
    CHECK(q.pop(v) == true); CHECK(v == 2);
    CHECK(q.pop(v) == true); CHECK(v == 3);
    CHECK(q.pop(v) == false);

    // Drain-and-refill cycles to exercise dummy promotion repeatedly.
    for (int round = 0; round < 100; ++round) {
        for (int i = 0; i < 10; ++i) q.push(round * 10 + i);
        for (int i = 0; i < 10; ++i) {
            CHECK(q.pop(v) == true);
            CHECK(v == round * 10 + i);
        }
        CHECK(q.size() == 0);
        CHECK(q.pop(v) == false);
    }
}

static void test_grows_unbounded() {
    UnboundedQueue1p1c q;
    const int N = 200000;   // far past anything bounded
    for (int i = 0; i < N; ++i) q.push(i);
    CHECK(q.size() == N);
    int v = 0;
    for (int i = 0; i < N; ++i) {
        CHECK(q.pop(v) == true);
        CHECK(v == i);
    }
    CHECK(q.size() == 0);
}

static void test_negative_and_extreme_values() {
    UnboundedQueue1p1c q;
    q.push(0);
    q.push(-1);
    q.push(2147483647);   // INT_MAX
    q.push(-2147483648);  // INT_MIN
    int v = 0;
    CHECK(q.pop(v) == true); CHECK(v == 0);
    CHECK(q.pop(v) == true); CHECK(v == -1);
    CHECK(q.pop(v) == true); CHECK(v == 2147483647);
    CHECK(q.pop(v) == true); CHECK(v == -2147483648);
    CHECK(q.pop(v) == false);
}

// ---- 2. Concurrency: SPSC ---------------------------------------------------

static void test_spsc_no_loss_or_dup() {
    const int N = 200000;
    UnboundedQueue1p1c q;
    std::vector<int> received;
    received.reserve(N);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) q.push(i);
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) std::this_thread::yield();
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(q.size() == 0);
}

// Producer much faster than consumer -> queue grows large, then drains.
static void test_producer_faster_grows_queue() {
    const int N = 100000;
    UnboundedQueue1p1c q;
    std::vector<int> received;
    received.reserve(N);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) q.push(i);
    });
    // Let the producer get ahead before the consumer starts.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) std::this_thread::yield();
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(q.size() == 0);
}

// Consumer faster than producer -> pop sees empty often.
static void test_consumer_faster_many_empty() {
    const int N = 50000;
    UnboundedQueue1p1c q;
    std::vector<int> received;
    received.reserve(N);
    std::atomic<int> empty_pops(0);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) {
            q.push(i);
            if ((i & 0xFF) == 0)
                std::this_thread::sleep_for(std::chrono::microseconds(2));
        }
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) {
                empty_pops.fetch_add(1, std::memory_order_relaxed);
            }
            received.push_back(v);
        }
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(empty_pops.load() > 0);   // empty path actually exercised
    CHECK(q.size() == 0);
}

// size() observed concurrently from a third thread should always be in
// the legal range [0, N].
static void test_size_bounds_under_load() {
    const int N = 50000;
    UnboundedQueue1p1c q;
    std::atomic<bool> stop(false);

    std::thread observer([&] {
        while (!stop.load()) {
            int s = q.size();
            CHECK(s >= 0);
            CHECK(s <= N);
        }
    });

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) q.push(i);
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

// Heavy contention: tight push loop, tight pop loop.
static void test_spsc_heavy() {
    const int N = 500000;
    UnboundedQueue1p1c q;
    std::atomic<long long> sum(0);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) q.push(i);
    });
    std::thread consumer([&] {
        int v = 0;
        for (int i = 0; i < N; ++i) {
            while (!q.pop(v)) std::this_thread::yield();
            CHECK(v == i);
            sum.fetch_add(v, std::memory_order_relaxed);
        }
    });

    producer.join();
    consumer.join();

    long long expected = (long long)N * (N - 1) / 2;
    CHECK(sum.load() == expected);
    CHECK(q.size() == 0);
}

// ---- 3. Independent instances ---------------------------------------------

static void test_independent_instances() {
    UnboundedQueue1p1c a, b;
    a.push(1); a.push(2);
    b.push(99);
    CHECK(a.size() == 2);
    CHECK(b.size() == 1);
    int v = 0;
    CHECK(a.pop(v) == true); CHECK(v == 1);
    CHECK(b.pop(v) == true); CHECK(v == 99);
    CHECK(a.pop(v) == true); CHECK(v == 2);
    CHECK(a.pop(v) == false);
    CHECK(b.pop(v) == false);
}

// Destructor must clean up a non-empty queue without leaking / crashing.
// (Run under a leak detector / valgrind for actual leak verification.)
static void test_dtor_with_nonempty_queue() {
    {
        UnboundedQueue1p1c q;
        for (int i = 0; i < 1000; ++i) q.push(i);
        // Pop some but not all; destructor should free the rest.
        int v = 0;
        for (int i = 0; i < 500; ++i) CHECK(q.pop(v));
    }   // dtor runs here
    // If we got here without crashing, basic dtor sanity is OK.
}

int main() {
    RUN(test_size_empty);
    RUN(test_push_then_pop_single);
    RUN(test_fifo_order);
    RUN(test_interleaved_push_pop);
    RUN(test_grows_unbounded);
    RUN(test_negative_and_extreme_values);

    RUN(test_spsc_no_loss_or_dup);
    RUN(test_producer_faster_grows_queue);
    RUN(test_consumer_faster_many_empty);
    RUN(test_size_bounds_under_load);
    RUN(test_spsc_heavy);

    RUN(test_independent_instances);
    RUN(test_dtor_with_nonempty_queue);

    std::printf("\nAll tests passed.\n");
    return 0;
}
