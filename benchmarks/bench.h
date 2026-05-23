#pragma once

#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include <algorithm>
#include <numeric>

struct BenchResult {
    std::string name;
    long long ops;
    double seconds;

    double ops_per_sec() const { return ops / seconds; }
    double ns_per_op() const { return (seconds * 1e9) / ops; }
};

inline BenchResult run_bench(const std::string& name,
                             long long ops,
                             const std::function<void()>& fn) {
    auto t0 = std::chrono::steady_clock::now();
    fn();
    auto t1 = std::chrono::steady_clock::now();
    double seconds = std::chrono::duration<double>(t1 - t0).count();
    BenchResult r{name, ops, seconds};
    std::printf("  %-50s %10lld ops  %8.3f s  %12.0f ops/s  %8.1f ns/op\n",
                r.name.c_str(), r.ops, r.seconds, r.ops_per_sec(), r.ns_per_op());
    return r;
}

inline void print_header(const std::string& component) {
    std::printf("\n=== %s ===\n", component.c_str());
    std::printf("  %-50s %10s     %8s     %12s   %8s\n",
                "scenario", "ops", "time", "ops/s", "ns/op");
}
