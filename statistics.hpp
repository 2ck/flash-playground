#pragma once

#include <cstdio>
#include <map>
#include <vector>

#include "util/logger.hpp"

class Statistics {
private:
    // Each of these is a <map chunk size (e.g. sector) to <map memory chunk
    // location (e.g. 10th sector) to num_ops>>
    //
    // In the end, this gives us a sparse counter of operations only for those
    // chunks (pages, sectors, ...) that have actually been touched
    typedef class ops_struct {
    private:
        std::map<size_t, std::map<size_t, size_t>> ops;
    public:
        void init(std::vector<size_t> ops_sizes) {
            for (size_t s : ops_sizes) {
                ops.emplace(s, std::map<size_t, size_t>{});
            }
        }

        void reset() {
            for (auto & [key, inner_map] : ops) {
                inner_map.clear();
            }
        }

        bool contains(size_t size) {
            return ops.contains(size);
        }

        void inc(size_t chunk_size, size_t chunk_idx) {
            if (contains(chunk_size))
                ops[chunk_size][chunk_idx]++;
        }

        size_t get_total() {
            size_t total = 0;
            for (auto [key, inner_map] : ops) {
                for (auto [pos, count] : inner_map)
                    total += count;
            }
            return total;
        }

        size_t get_total_size() {
            size_t total_size = 0;
            for (auto [key, inner_map] : ops) {
                for (auto [pos, count] : inner_map)
                    total_size += count * key;
            }
            return total_size;
        }

        void dump() {
            for (auto [key, inner_map] : ops) {
                size_t total = 0;
                for (auto [pos, count] : inner_map)
                    total += count;
                if (total == 0)
                    continue;

                printf("%lu: ", key);
                for (auto [pos, count] : inner_map)
                    printf("[%lu: %lu]", pos, count);
                printf("\n");
            }
        }

        void dump_condensed_counts() {
            for (auto [key, inner_map] : ops) {
                size_t total = 0;
                for (auto [pos, count] : inner_map)
                    total += count;
                if (total > 0)
                    printf("%ld of size %ld, ", total, key);
            }
        }
    } ops_struct;
    ops_struct read_ops;
    ops_struct write_ops;
    ops_struct erase_ops;

public:
    void init(std::vector<size_t> read_sizes,
                std::vector<size_t> write_sizes,
                std::vector<size_t> erase_sizes,
                size_t flash_size)
    {
        read_ops.init(read_sizes);
        write_ops.init(write_sizes);
        erase_ops.init(erase_sizes);
    }

    void reset() {
        read_ops.reset();
        write_ops.reset();
        erase_ops.reset();
    }

    bool is_readable(size_t size) {
        if (!read_ops.contains(size)) {
            LOG_WARN("%lu Bytes is not a readable size", size);
            return false;
        }
        return true;
    }

    bool is_writable(size_t size) {
        if (!write_ops.contains(size)) {
            LOG_WARN("%lu Bytes is not a writable size", size);
            return false;
        }
        return true;
    }

    bool is_erasable(size_t size) {
        if (!erase_ops.contains(size)) {
            LOG_WARN("%lu Bytes is not an erasable size", size);
            return false;
        }
        return true;
    }

    void inc_reads(size_t chunk_size, size_t chunk_idx) {
        read_ops.inc(chunk_size, chunk_idx);
    }

    void inc_writes(size_t chunk_size, size_t chunk_idx) {
        write_ops.inc(chunk_size, chunk_idx);
    }

    void inc_erases(size_t chunk_size, size_t chunk_idx) {
        erase_ops.inc(chunk_size, chunk_idx);
    }

    size_t get_reads() {
        return read_ops.get_total();
    }

    size_t get_read_size() {
        return read_ops.get_total_size();
    }

    size_t get_writes() {
        return write_ops.get_total();
    }

    size_t get_write_size() {
        return write_ops.get_total_size();
    }

    size_t get_erases() {
        return erase_ops.get_total();
    }

    void dump_reads() {
        read_ops.dump();
    }
    void dump_writes() {
        write_ops.dump();
    }
    void dump_erases() {
        erase_ops.dump();
    }

    void dump_condensed_reads() {
        read_ops.dump_condensed_counts();
    }
    void dump_condensed_writes() {
        write_ops.dump_condensed_counts();
    }
    void dump_condensed_erases() {
        erase_ops.dump_condensed_counts();
    }
};
