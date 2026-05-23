#include "../src/BoundedQueue_impl.h"
#include "bench.h"

#include <thread>
#include <vector>

static void single_thread(long long ops, int capacity) {
    BoundedQueue q(capacity);
    run_bench("single-thread push+pop (cap=" + std::to_string(capacity) + ")", ops * 2, [&]{
        for (long long i = 0; i < ops; ++i) {
            q.push(static_cast<int>(i));
            (void)q.pop();
        }
    });
}

static void spsc(long long ops, int capacity) {
    BoundedQueue q(capacity);
    run_bench("1 producer / 1 consumer (cap=" + std::to_string(capacity) + ")", ops * 2, [&]{
        std::thread prod([&]{
            for (long long i = 0; i < ops; ++i) q.push(static_cast<int>(i));
        });
        std::thread cons([&]{
            for (long long i = 0; i < ops; ++i) (void)q.pop();
        });
        prod.join();
        cons.join();
    });
}

static void mpmc(long long ops_per_thread, int capacity, int producers, int consumers) {
    BoundedQueue q(capacity);
    long long total = ops_per_thread * (producers + consumers);
    std::string label = std::to_string(producers) + "p/" + std::to_string(consumers) +
                        "c (cap=" + std::to_string(capacity) + ")";
    run_bench(label, total, [&]{
        std::vector<std::thread> threads;
        threads.reserve(producers + consumers);
        for (int i = 0; i < producers; ++i)
            threads.emplace_back([&]{
                for (long long j = 0; j < ops_per_thread; ++j) q.push(static_cast<int>(j));
            });
        for (int i = 0; i < consumers; ++i)
            threads.emplace_back([&]{
                for (long long j = 0; j < ops_per_thread; ++j) (void)q.pop();
            });
        for (auto& t : threads) t.join();
    });
}

int main() {
    print_header("BoundedQueue (mutex + cond var, MPMC)");
    single_thread(1'000'000, 1024);
    spsc(1'000'000, 1024);
    mpmc(250'000, 1024, 2, 2);
    mpmc(125'000, 1024, 4, 4);
    mpmc(125'000, 64, 4, 4);
    return 0;
}
