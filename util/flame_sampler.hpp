#pragma once
#include <atomic>
#include <cpptrace/cpptrace.hpp>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Collect and output stack trace that can function as input for flamegraph.pl
namespace flame_sampler {

inline std::string sanitize(std::string s) {
    // flamegraph "folded" format forbids semicolons in names; spaces are ugly
    for (char &c : s) {
        if (c == ';') {
            c = '_';
        } else if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    return s;
}

static struct Aggregator {
    std::mutex m;
    std::unordered_map<std::string, uint64_t> counts;
    void add(std::string_view folded) {
        std::lock_guard<std::mutex> g(m);
        counts[std::string(folded)]++;
    }
    void dump_folded(const std::string &path) {
        std::ofstream out(path);
        for (auto &[stack, cnt] : counts) {
            out << stack << " " << cnt << "\n";
        }
    }
} agg;

static std::atomic<bool> sampling_enabled_flag{false}; // start disabled
inline void enable_sampling() {
    sampling_enabled_flag.store(true, std::memory_order_release);
}
inline void disable_sampling() {
    sampling_enabled_flag.store(false, std::memory_order_release);
}
inline bool sampling_enabled() {
    return sampling_enabled_flag.load(std::memory_order_acquire);
}

// Convert frames (leaf-first) -> folded string "root;...;leaf"
inline std::string
to_folded_from_frames(const std::vector<cpptrace::stacktrace_frame> &frames,
                      int skip_top = 1, int max_depth = 256) {
    std::string out;
    const int n = (int)frames.size();
    int depth = 0;
    // At this point, the "top" is the least nested part of the stack trace, so
    // _start, then main, and so on. With the default skip_top = 1, we discard
    // the start symbol. On the other end, i=0, the "bottom", is at the deepest
    // nesting, so our sample_here function itself, which we also discard.
    for (int i = n - 1 - skip_top; i >= 1 && depth < max_depth; --i, ++depth) {
        const auto &f = frames[i];
        std::string name = !f.symbol.empty() ? f.symbol : f.to_string();
        if (!out.empty()) {
            out.push_back(';');
        }
        out += sanitize(name);
    }
    return out;
}

inline void sample_here() {
    if (!sampling_enabled()) {
        return;
    }
    auto st = cpptrace::generate_trace();
    auto folded = to_folded_from_frames(st.frames);
    if (!folded.empty()) {
        agg.add(folded);
    }
}

inline void dump(const std::string &path = "stacks.folded") {
    agg.dump_folded(path);
}

} // namespace flame_sampler

#ifndef TRACE_OPS
#  define TRACE_OPS 1
#endif
#if TRACE_OPS
#  define FLAME_SAMPLE() flame_sampler::sample_here()
#else
#  define FLAME_SAMPLE() (void)0
#endif
