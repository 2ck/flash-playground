#pragma once

#include <numeric>
#include <map>
#include <memory>

#include "util/logger.hpp"
#include "util/flame_sampler.hpp"
#include "device.hpp"
#include "statistics.hpp"


#define KiB(x) (1024U * x)
#define MiB(x) (1024U * 1024 * x)

class VirtualNORFlash : public Device {
private:
    std::unique_ptr<uint8_t[]> memory;

    struct SnapshotKey {
        std::string fs_name;
        size_t percent;
        bool keep_files;

        // comparison needed for std::map
        bool operator<(SnapshotKey const& other) const noexcept {
            if (fs_name != other.fs_name)
                return fs_name < other.fs_name;
            if (percent != other.percent)
                return percent < other.percent;
            return keep_files < other.keep_files;
        }
    };
    std::map<SnapshotKey, std::unique_ptr<uint8_t[]>> snapshots;

    Statistics statistics;

    bool in_bounds(size_t addr, size_t len) {
        if ((addr + len) > config.size) {
            LOG_ERR("Out of bounds %zuB access at %zu (total size=%zu)\n",
                    len, addr, config.size);
            return false;
        }
        return true;
    }

public:
    VirtualNORFlash(const Config& cfg) : Device(cfg) {
        memory = std::make_unique<uint8_t[]>(config.size);

        // TODO: think about better implementation
        std::vector<size_t> readable_sizes, writable_sizes;

        if (config.read_granularity == Config::BYTE_WISE) {
            readable_sizes.resize(config.page_size);
            std::iota(readable_sizes.begin(), readable_sizes.end(), 1);
        } else {
            readable_sizes = {config.page_size};
        }
        if (config.write_granularity == Config::BYTE_WISE) {
            writable_sizes.resize(config.page_size);
            std::iota(writable_sizes.begin(), writable_sizes.end(), 1);
        } else {
            writable_sizes = {config.page_size};
        }

        statistics.init(readable_sizes,       // readable
                        writable_sizes,       // writable
                        {config.sector_size}, // erasable
                        config.size);

        // "zero" allocated memory (actually set everything to 0xFF)
        phys_chip_erase();
    }

    ~VirtualNORFlash() = default;

    void reset() {
        phys_chip_erase();
        statistics.reset();
    }

    void reset_statistics() {
        statistics.reset();
    }

    size_t total_reads() {
        return statistics.get_reads();
    }

    size_t total_read_size() {
        return statistics.get_read_size();
    }

    size_t total_writes() {
        return statistics.get_writes();
    }

    size_t total_write_size() {
        return statistics.get_write_size();
    }

    size_t total_erases() {
        return statistics.get_erases();
    }

    size_t count_free_pages() {
        size_t count = 0;
        for (size_t p = 0; p < config.num_pages(); p++) {
            uint8_t* pg = memory.get() + p * config.page_size;
            bool pg_free = true;
            for (size_t i = 0; i < config.page_size; i++) {
                if (pg[i] != 0xFF) {
                    pg_free = false;
                    break;
                }
            }
            if (pg_free) {
                count++;
            }
        }
        return count;
    }

    void dump_region(size_t start, size_t len) {
        if (!in_bounds(start, len))
            return;

        printf("Dumping %s (size is %zu) %zu at offs %zu\n",
               len == config.page_size ? "page" : "", len, start / len, start);
        for (size_t i = 0; i < len; i++) {
            printf("%.2X", memory[start + i]);
            // line break after every 64th byte
            if ((i + 1) % 64 == 0)
                printf("\n");
        }
    }

    void take_snapshot(std::string fs_name, size_t percent, bool keep_files) {
        auto snapshot_memory = std::make_unique<uint8_t[]>(config.size);
        std::memcpy(snapshot_memory.get(), memory.get(), config.size);
        snapshots[{fs_name, percent, keep_files}] = std::move(snapshot_memory);
    }

    bool load_snapshot(std::string fs_name, size_t percent, bool keep_files) {
        // uint8_t* snapshot_memory =;
        auto it = snapshots.find({fs_name, percent, keep_files});
        // swap pointers if possible
        if (it == snapshots.end()) {
            return false;
        } else {
            std::memcpy(memory.get(), it->second.get(), config.size);
            return true;
        }
    }


    void phys_chip_erase() {
        std::memset(memory.get(), 0xFF, config.size);
    }

    int phys_write(size_t start, size_t len, uint8_t* buf) {
        if (!buf)
            return -1;

        if (!in_bounds(start, len))
            return -1;

        // NOTE: we allow writes of unsupported sizes regardless,
        // mostly for NF2FS compatibility (the proper solution
        // would be to split up the writes)
        if (!statistics.is_writable(len))
            (void)0;
            // return -1;

        // Make copy of input data to prevent overwriting it, e.g. in FI
        std::vector<uint8_t> buf_cpy(len);
        memcpy(buf_cpy.data(), buf, len);

        uint8_t* write_loc = (uint8_t*)(memory.get() + start);

        fi.notify(FI::BEFORE_WRITE, write_loc, buf_cpy.data(), len);

        // Check that the write is valid and write byte by byte
        for (size_t i = 0; i < len; i++) {
            // Byte looks erased, this is fine
            if (write_loc[i] == 0xFF)
                write_loc[i] = buf_cpy[i];
            // Check that no zeroes were set to ones. Example:
            //   old  = 0b1101, new  = 0b0011
            //   ~old = 0b0010
            //        & 0b0011
            //        = 0b0010
            // NOTE: It is assumed that every chip supports
            // writing 1->0 without erasing, even if the page has
            // already been written to previously.
            if ((~write_loc[i] & buf_cpy[i]) == 0)
                write_loc[i] = buf_cpy[i];

#if 1
            // SPIFFS expects to be able to write arbitrary bytes
            // and relies on the flash only flipping ones to zeroes,
            // with no change to 0 bits, so we `and` the old and new byte
            write_loc[i] = write_loc[i] & buf_cpy[i];
#else
            // Don't handle apparently invalid writes
            LOG_WARN("Invalid write to non-erased memory at offs %zu with size %lu",
                start, len);
            LOG_WARN("Byte %zu was 0x%02x and was going to be 0x%02x", i, write_loc[i], buf_cpy[i]);
            return -1;
#endif
        }

        fi.notify(FI::AFTER_WRITE, write_loc, buf_cpy.data(), len);

        // We write the n-th, e.g. page, where n = start / len
        statistics.inc_writes(len, start / len);

        FLAME_SAMPLE();

        return 0;
    }

    int phys_erase(size_t start, size_t len) {
        if (!in_bounds(start, len))
            return -1;

        if (!statistics.is_erasable(len))
            return -1;

        uint8_t* erase_loc = (uint8_t*)(memory.get() + start);

        fi.notify(FI::BEFORE_ERASE, erase_loc, nullptr, len);

        std::memset(erase_loc, 0xFF, len);

        fi.notify(FI::AFTER_ERASE, erase_loc, nullptr, len);

        statistics.inc_erases(len, start / len);

        FLAME_SAMPLE();

        return 0;
    }

    int phys_read(size_t start, size_t len, uint8_t* buf) {
        if (!buf)
            return -1;

        if (!in_bounds(start, len))
            return -1;

        // check ignored, see phys_write for reasoning
        if (!statistics.is_readable(len))
            (void)0;
            // return -1;

        uint8_t* read_loc = (uint8_t*)(memory.get() + start);

        fi.notify(FI::BEFORE_READ, read_loc, buf, len);

        // Copy data from flash into buffer
        std::memcpy(buf, read_loc, len);

        fi.notify(FI::AFTER_READ, read_loc, buf, len);

        statistics.inc_reads(len, start / len);

        FLAME_SAMPLE();

        return 0;
    }
};
