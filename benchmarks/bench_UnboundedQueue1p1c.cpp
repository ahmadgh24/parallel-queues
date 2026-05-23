#include "../src/UnboundedQueue1p1c_impl.h"
#include "bench.h"

#include <thread>

static void single_thread(long long ops) {
    UnboundedQueue1p1c q;
    run_bench("single-thread push+pop", ops * 2, [&]{
        int v;
        for (long long i = 0; i < ops; ++i) {
            q.push(static_cast<int>(i));
            (void)q.pop(v);
        }
    });
}

static void spsc(long long ops) {
    UnboundedQueue1p1c q;
    run_bench("1 producer / 1 consumer", ops * 2, [&]{
        std::thread prod([&]{
            for (long long i = 0; i < ops; ++i) q.push(static_cast<int>(i));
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
    print_header("UnboundedQueue1p1c (lock-free linked list, SPSC)");
    single_thread(2'000'000);
    spsc(2'000'000);
    spsc(5'000'000);
    return 0;
}
