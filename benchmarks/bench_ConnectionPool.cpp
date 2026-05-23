#include <iostream>
#include <streambuf>

#include "../src/ConnectionPool_Impl.h"
#include "bench.h"

#include <thread>
#include <vector>

// Silences the chatty std::cout in Connection ctor/dtor/use().
class NullBuf : public std::streambuf {
protected:
    int overflow(int c) override { return c; }
};
struct CoutSilencer {
    NullBuf null_buf;
    std::streambuf* old;
    CoutSilencer() : null_buf(), old(std::cout.rdbuf(&null_buf)) {}
    ~CoutSilencer() { std::cout.rdbuf(old); }
};

static void single_thread(long long ops, size_t pool_size) {
    CoutSilencer silence;
    ConnectionPool pool(pool_size);
    run_bench("single-thread borrow+release (pool=" + std::to_string(pool_size) + ")", ops, [&]{
        for (long long i = 0; i < ops; ++i) {
            auto c = pool.borrowConnection();
            (void)c;
        }
    });
}

static void contended(long long ops_per_thread, size_t pool_size, int threads_n) {
    CoutSilencer silence;
    ConnectionPool pool(pool_size);
    long long total = ops_per_thread * threads_n;
    std::string label = std::to_string(threads_n) + " threads borrow+release (pool=" +
                        std::to_string(pool_size) + ")";
    run_bench(label, total, [&]{
        std::vector<std::thread> ts;
        ts.reserve(threads_n);
        for (int i = 0; i < threads_n; ++i) {
            ts.emplace_back([&]{
                for (long long j = 0; j < ops_per_thread; ++j) {
                    auto c = pool.borrowConnection();
                    c->use();
                }
            });
        }
        for (auto& t : ts) t.join();
    });
}

int main() {
    print_header("ConnectionPool (mutex + cond var)");
    single_thread(500'000, 8);
    contended(100'000, 8, 2);
    contended(50'000, 8, 4);
    contended(25'000, 8, 8);
    contended(25'000, 4, 8);
    return 0;
}
