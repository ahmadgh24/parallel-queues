// Compile: g++ -std=c++11 -pthread -O2 -Wall -Wextra test_BoundedQueue.cpp -o test_bq
// Run:     ./test_bq

#include "BoundedQueue_impl.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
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
    BoundedQueue q(4);
    CHECK(q.size() == 0);
}

static void test_push_then_pop_single() {
    BoundedQueue q(4);
    q.push(42);
    CHECK(q.size() == 1);
    CHECK(q.pop() == 42);
    CHECK(q.size() == 0);
}

static void test_fifo_order() {
    BoundedQueue q(8);
    for (int i = 0; i < 8; ++i) q.push(i);
    CHECK(q.size() == 8);
    for (int i = 0; i < 8; ++i) CHECK(q.pop() == i);
    CHECK(q.size() == 0);
}

static void test_wraparound() {
    // Push/pop interleaved so head crosses the buffer end multiple times.
    BoundedQueue q(3);
    q.push(1); q.push(2);
    CHECK(q.pop() == 1);
    q.push(3); q.push(4);          // wraps
    CHECK(q.pop() == 2);
    CHECK(q.pop() == 3);
    q.push(5); q.push(6);          // wraps again
    CHECK(q.pop() == 4);
    CHECK(q.pop() == 5);
    CHECK(q.pop() == 6);
    CHECK(q.size() == 0);
}

static void test_fill_to_capacity_then_drain() {
    const int N = 100;
    BoundedQueue q(N);
    for (int i = 0; i < N; ++i) q.push(i * 7);
    CHECK(q.size() == N);
    for (int i = 0; i < N; ++i) CHECK(q.pop() == i * 7);
    CHECK(q.size() == 0);
}

// ---- 2. Blocking semantics --------------------------------------------------

// pop on empty must block until a push happens.
static void test_pop_blocks_until_push() {
    BoundedQueue q(2);
    std::atomic<bool> popped(false);
    std::atomic<int>  got(0);

    std::thread consumer([&] {
        int v = q.pop();
        got.store(v);
        popped.store(true);
    });

    // Give the consumer time to actually block on the CV.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!popped.load()); // still blocked

    q.push(123);
    consumer.join();
    CHECK(popped.load());
    CHECK(got.load() == 123);
}

// push on full must block until a pop happens.
static void test_push_blocks_until_pop() {
    BoundedQueue q(2);
    q.push(1);
    q.push(2); // now full
    CHECK(q.size() == 2);

    std::atomic<bool> pushed(false);
    std::thread producer([&] {
        q.push(3);            // should block
        pushed.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!pushed.load());    // producer is blocked

    int v = q.pop();
    CHECK(v == 1);
    producer.join();
    CHECK(pushed.load());
    CHECK(q.pop() == 2);
    CHECK(q.pop() == 3);
}

// Capacity must never be exceeded, even under pressure.
static void test_capacity_never_exceeded() {
    const int CAP = 4;
    BoundedQueue q(CAP);
    std::atomic<bool> stop(false);

    // Probe size() concurrently; it must always be in [0, CAP].
    std::thread observer([&] {
        while (!stop.load()) {
            int s = q.size();
            CHECK(s >= 0);
            CHECK(s <= CAP);
        }
    });

    std::vector<std::thread> producers;
    for (int p = 0; p < 4; ++p) {
        producers.emplace_back([&, p] {
            for (int i = 0; i < 1000; ++i) q.push(p * 10000 + i);
        });
    }
    std::vector<std::thread> consumers;
    std::atomic<int> consumed(0);
    for (int c = 0; c < 4; ++c) {
        consumers.emplace_back([&] {
            while (consumed.fetch_add(1) < 4 * 1000) (void)q.pop();
        });
    }

    for (auto& t : producers) t.join();
    // We may have over-incremented consumed; pop the rest fairly.
    // Simpler: ensure consumers exit by signaling via a sentinel-free count check.
    for (auto& t : consumers) t.join();
    stop.store(true);
    observer.join();
    CHECK(q.size() == 0);
}

// ---- 3. Concurrency: SPSC, MPMC --------------------------------------------

static void test_spsc_no_loss_or_dup() {
    const int N = 50000;
    BoundedQueue q(64);

    std::vector<int> received;
    received.reserve(N);

    std::thread producer([&] {
        for (int i = 0; i < N; ++i) q.push(i);
    });
    std::thread consumer([&] {
        for (int i = 0; i < N; ++i) received.push_back(q.pop());
    });

    producer.join();
    consumer.join();

    CHECK((int)received.size() == N);
    // SPSC must preserve FIFO order.
    for (int i = 0; i < N; ++i) CHECK(received[i] == i);
    CHECK(q.size() == 0);
}

static void test_mpmc_no_loss_or_dup() {
    const int PRODUCERS = 4;
    const int CONSUMERS = 4;
    const int PER_PRODUCER = 10000;
    const int TOTAL = PRODUCERS * PER_PRODUCER;
    BoundedQueue q(32);

    std::vector<std::thread> producers;
    for (int p = 0; p < PRODUCERS; ++p) {
        producers.emplace_back([&, p] {
            int base = p * PER_PRODUCER;
            for (int i = 0; i < PER_PRODUCER; ++i) q.push(base + i);
        });
    }

    std::mutex result_mtx;
    std::vector<int> all;
    all.reserve(TOTAL);
    std::atomic<int> remaining(TOTAL);

    std::vector<std::thread> consumers;
    for (int c = 0; c < CONSUMERS; ++c) {
        consumers.emplace_back([&] {
            std::vector<int> local;
            while (true) {
                int left = remaining.fetch_sub(1);
                if (left <= 0) { remaining.fetch_add(1); break; }
                local.push_back(q.pop());
            }
            std::lock_guard<std::mutex> lk(result_mtx);
            all.insert(all.end(), local.begin(), local.end());
        });
    }

    for (auto& t : producers) t.join();
    for (auto& t : consumers) t.join();

    CHECK((int)all.size() == TOTAL);
    // Every value [0, TOTAL) must appear exactly once. No loss, no duplication.
    std::set<int> uniq(all.begin(), all.end());
    CHECK((int)uniq.size() == TOTAL);
    CHECK(*uniq.begin() == 0);
    CHECK(*uniq.rbegin() == TOTAL - 1);
    CHECK(q.size() == 0);
}

// Stress: many producers/consumers, capacity = 1 to maximize contention.
static void test_stress_cap1() {
    const int PRODUCERS = 8;
    const int CONSUMERS = 8;
    const int PER_PRODUCER = 2000;
    const int TOTAL = PRODUCERS * PER_PRODUCER;
    BoundedQueue q(1);

    std::vector<std::thread> producers;
    for (int p = 0; p < PRODUCERS; ++p) {
        producers.emplace_back([&, p] {
            for (int i = 0; i < PER_PRODUCER; ++i) q.push(p * PER_PRODUCER + i);
        });
    }

    std::atomic<int> remaining(TOTAL);
    std::atomic<long long> sum(0);
    std::vector<std::thread> consumers;
    for (int c = 0; c < CONSUMERS; ++c) {
        consumers.emplace_back([&] {
            while (true) {
                int left = remaining.fetch_sub(1);
                if (left <= 0) { remaining.fetch_add(1); break; }
                sum.fetch_add(q.pop());
            }
        });
    }

    for (auto& t : producers) t.join();
    for (auto& t : consumers) t.join();

    long long expected = 0;
    for (int p = 0; p < PRODUCERS; ++p)
        for (int i = 0; i < PER_PRODUCER; ++i)
            expected += p * PER_PRODUCER + i;

    CHECK(sum.load() == expected);
    CHECK(q.size() == 0);
}

// Wake-up correctness: many consumers parked on empty queue, single push
// must wake exactly one of them and not lose the value.
static void test_many_waiters_single_push() {
    BoundedQueue q(4);
    const int CONSUMERS = 16;
    std::atomic<int> wokeWith(-1);
    std::atomic<int> wokeCount(0);

    std::vector<std::thread> ts;
    for (int i = 0; i < CONSUMERS; ++i) {
        ts.emplace_back([&] {
            int v = q.pop();
            wokeWith.store(v);
            wokeCount.fetch_add(1);
        });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(wokeCount.load() == 0);

    // Wake them one at a time.
    for (int i = 0; i < CONSUMERS; ++i) q.push(1000 + i);

    for (auto& t : ts) t.join();
    CHECK(wokeCount.load() == CONSUMERS);
    CHECK(q.size() == 0);
}

// Symmetric: many producers blocked on a full queue, draining wakes them.
static void test_many_waiters_full_queue() {
    const int CAP = 2;
    BoundedQueue q(CAP);
    q.push(0); q.push(1); // full

    const int PRODUCERS = 16;
    std::atomic<int> done(0);
    std::vector<std::thread> ts;
    for (int i = 0; i < PRODUCERS; ++i) {
        ts.emplace_back([&, i] {
            q.push(100 + i);
            done.fetch_add(1);
        });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(done.load() == 0); // all blocked

    // Drain enough to let everyone through.
    for (int i = 0; i < PRODUCERS + CAP; ++i) (void)q.pop();
    for (auto& t : ts) t.join();
    CHECK(done.load() == PRODUCERS);
    CHECK(q.size() == 0);
}

// ---- 4. Independent instances don't interfere -----------------------------

static void test_independent_instances() {
    BoundedQueue a(2), b(2);
    a.push(1);
    CHECK(a.size() == 1);
    CHECK(b.size() == 0);
    b.push(99);
    CHECK(a.pop() == 1);
    CHECK(b.pop() == 99);
}

int main() {
    RUN(test_size_empty);
    RUN(test_push_then_pop_single);
    RUN(test_fifo_order);
    RUN(test_wraparound);
    RUN(test_fill_to_capacity_then_drain);

    RUN(test_pop_blocks_until_push);
    RUN(test_push_blocks_until_pop);
    RUN(test_capacity_never_exceeded);

    RUN(test_spsc_no_loss_or_dup);
    RUN(test_mpmc_no_loss_or_dup);
    RUN(test_stress_cap1);
    RUN(test_many_waiters_single_push);
    RUN(test_many_waiters_full_queue);

    RUN(test_independent_instances);

    std::printf("\nAll tests passed.\n");
    return 0;
}
