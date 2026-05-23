// Compile: g++ -std=c++14 -pthread -O2 -Wall -Wextra test_ConnectionPool.cpp -o test_cp
// Run:     ./test_cp

#include <iostream>          // Connection.h uses std::cout but doesn't include this
#include <condition_variable> // ConnectionPool_Impl.h uses std::condition_variable but may not include it
#include "ConnectionPool_Impl.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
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

// ---- 1. Basic borrow/return ------------------------------------------------

static void test_borrow_returns_valid_connection() {
    ConnectionPool pool(2);
    auto c = pool.borrowConnection();
    CHECK(c != nullptr);
    c->use(); // should not crash
}

static void test_return_on_destruction() {
    // Pool of 1: borrow, drop, borrow again — must succeed without blocking.
    ConnectionPool pool(1);
    {
        auto c = pool.borrowConnection();
        CHECK(c != nullptr);
    } // c destroyed — connection should be returned to pool

    // If return-on-destruction worked, this borrow completes immediately.
    std::atomic<bool> got(false);
    std::thread t([&] {
        auto c2 = pool.borrowConnection();
        CHECK(c2 != nullptr);
        got.store(true);
    });
    t.join();
    CHECK(got.load());
}

static void test_borrow_all_then_return_all() {
    const size_t N = 5;
    ConnectionPool pool(N);
    std::vector<std::shared_ptr<Connection>> held;
    for (size_t i = 0; i < N; ++i) held.push_back(pool.borrowConnection());
    for (auto& c : held) CHECK(c != nullptr);

    // All distinct objects — no two borrowers should hold the same connection.
    std::set<Connection*> raws;
    for (auto& c : held) raws.insert(c.get());
    CHECK(raws.size() == N);

    held.clear(); // return all

    // Should be able to borrow N again.
    for (size_t i = 0; i < N; ++i) {
        auto c = pool.borrowConnection();
        CHECK(c != nullptr);
    }
}

// ---- 2. Sharing semantics --------------------------------------------------

// A borrowed connection can be shared, and is only returned when the LAST
// shared_ptr to it is destroyed.
static void test_shared_pointer_keeps_alive() {
    ConnectionPool pool(1);
    auto a = pool.borrowConnection();
    auto b = a; // shared
    auto c = a; // shared
    CHECK(a.use_count() == 3);

    // Pool is empty (only 1 connection, currently borrowed). A second borrow
    // must block.
    std::atomic<bool> got(false);
    std::thread t([&] {
        auto x = pool.borrowConnection();
        got.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!got.load()); // still blocked

    b.reset();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(!got.load()); // still blocked — `a` and `c` still hold it

    c.reset();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(!got.load()); // still blocked — `a` still holds it

    a.reset(); // last reference — should return to pool and unblock the waiter
    t.join();
    CHECK(got.load());
}

// ---- 3. Blocking when pool is empty ----------------------------------------

static void test_borrow_blocks_when_empty() {
    ConnectionPool pool(1);
    auto held = pool.borrowConnection();

    std::atomic<bool> got(false);
    std::thread t([&] {
        auto c = pool.borrowConnection();
        got.store(true);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(!got.load()); // blocked, pool is empty

    held.reset(); // return — should wake the waiter
    t.join();
    CHECK(got.load());
}

static void test_many_waiters_woken_as_returns_happen() {
    const int N = 8;
    ConnectionPool pool(2);
    auto h1 = pool.borrowConnection();
    auto h2 = pool.borrowConnection(); // pool empty

    std::atomic<int> done(0);
    std::vector<std::thread> ts;
    for (int i = 0; i < N; ++i) {
        ts.emplace_back([&] {
            auto c = pool.borrowConnection();
            CHECK(c != nullptr);
            // Hold briefly so contention is real, then release.
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            done.fetch_add(1);
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(done.load() == 0); // all parked

    h1.reset();
    h2.reset();

    for (auto& t : ts) t.join();
    CHECK(done.load() == N);
}

// ---- 4. Concurrency stress -------------------------------------------------

// Many threads borrow, briefly use, and release. Pool must never hand out the
// same connection to two live borrowers, and every thread must eventually
// finish (no deadlock, no lost wakeup).
static void test_no_double_borrow_under_contention() {
    const size_t POOL = 4;
    const int    THREADS = 32;
    const int    ITERS_PER_THREAD = 500;

    ConnectionPool pool(POOL);

    std::mutex live_mtx;
    std::set<Connection*> live; // currently-borrowed raw pointers

    std::atomic<int> ops(0);
    std::vector<std::thread> ts;
    for (int i = 0; i < THREADS; ++i) {
        ts.emplace_back([&] {
            for (int k = 0; k < ITERS_PER_THREAD; ++k) {
                auto c = pool.borrowConnection();
                CHECK(c != nullptr);
                {
                    std::lock_guard<std::mutex> lk(live_mtx);
                    // Must not already be borrowed by anyone else.
                    auto ins = live.insert(c.get());
                    CHECK(ins.second);
                    CHECK(live.size() <= POOL);
                }
                // Simulate use.
                c->use();
                {
                    std::lock_guard<std::mutex> lk(live_mtx);
                    live.erase(c.get());
                }
                ops.fetch_add(1);
                // Let `c` drop here — returns to pool.
            }
        });
    }
    for (auto& t : ts) t.join();

    CHECK(ops.load() == THREADS * ITERS_PER_THREAD);
    CHECK(live.empty());

    // Pool should be fully replenished — borrow POOL connections without blocking.
    std::vector<std::shared_ptr<Connection>> all;
    for (size_t i = 0; i < POOL; ++i) all.push_back(pool.borrowConnection());
    std::set<Connection*> raws;
    for (auto& c : all) raws.insert(c.get());
    CHECK(raws.size() == POOL);
}

// Sharing across threads: one thread borrows, hands the shared_ptr to several
// others; the connection should only return to the pool once all threads drop it.
static void test_shared_across_threads() {
    ConnectionPool pool(1);
    auto c = pool.borrowConnection();

    const int SHARERS = 8;
    std::vector<std::thread> ts;
    for (int i = 0; i < SHARERS; ++i) {
        std::shared_ptr<Connection> copy = c; // shared
        ts.emplace_back([copy] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            copy->use();
        });
    }

    // Meanwhile a borrower waits for the connection to come back.
    std::atomic<bool> got(false);
    std::thread waiter([&] {
        auto c2 = pool.borrowConnection();
        got.store(true);
    });

    // Original holder lets go; sharer threads still hold copies.
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    c.reset();

    // Waiter must NOT have gotten it yet — sharers are still alive.
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(!got.load());

    for (auto& t : ts) t.join(); // sharers drop their copies
    waiter.join();
    CHECK(got.load());
}

// ---- 5. FIFO-ish fairness sanity (not strict) ------------------------------

// Not a hard requirement of the spec, but a sanity check: when many waiters
// are parked and connections become available one by one, they should all
// eventually be served (no starvation / lost notifications).
static void test_no_starvation() {
    ConnectionPool pool(1);
    auto held = pool.borrowConnection();

    const int W = 20;
    std::atomic<int> served(0);
    std::vector<std::thread> ts;
    for (int i = 0; i < W; ++i) {
        ts.emplace_back([&] {
            auto c = pool.borrowConnection();
            served.fetch_add(1);
            // Release immediately so the next waiter can proceed.
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    held.reset(); // kick off the cascade

    for (auto& t : ts) t.join();
    CHECK(served.load() == W);
}

int main() {
    RUN(test_borrow_returns_valid_connection);
    RUN(test_return_on_destruction);
    RUN(test_borrow_all_then_return_all);

    RUN(test_shared_pointer_keeps_alive);

    RUN(test_borrow_blocks_when_empty);
    RUN(test_many_waiters_woken_as_returns_happen);

    RUN(test_no_double_borrow_under_contention);
    RUN(test_shared_across_threads);

    RUN(test_no_starvation);

    std::printf("\nAll tests passed.\n");
    return 0;
}
