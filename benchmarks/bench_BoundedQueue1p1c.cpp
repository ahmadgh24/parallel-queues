#include "../src/BoundedQueue1p1c_impl.h"
#include "bench.h"

#include <thread>

static void single_thread(long long ops, int capacity) {
    BoundedQueue1p1c q(capacity);
    run_bench("single-thread push+pop (cap=" + std::to_string(capacity) + ")", ops * 2, [&]{
        int v;
        for (long long i = 0; i < ops; ++i) {
            q.push(static_cast<int>(i));
            (void)q.pop(v);
        }
    });
}

static void spsc(long long ops, int capacity) {
    BoundedQueue1p1c q(capacity);
    run_bench("1 producer / 1 consumer (cap=" + std::to_string(capacity) + ")", ops * 2, [&]{
        std::thread prod([&]{
            for (long long i = 0; i < ops;) {
                if (q.push(static_cast<int>(i))) ++i;
            }
        });
        std::thread cons([&]{
            int v;
            for (long long i = 0; i < ops;) {
                if (q.pop(v)) ++i;
            }
        });
        prod.join();
        cons.join();
    });
}

int main() {
    print_header("BoundedQueue1p1c (lock-free, SPSC)");
    single_thread(5'000'000, 1024);
    spsc(5'000'000, 1024);
    spsc(5'000'000, 64);
    spsc(5'000'000, 8);
    return 0;
}
