#pragma once

#include <map>
#include <memory>
#include <numeric>

#include "device.hpp"
#include "trace.hpp"
#include "util/flame_sampler.hpp"
#include "util/logger.hpp"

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
        bool operator<(SnapshotKey const &other) const noexcept {
            if (fs_name != other.fs_name) {
                return fs_name < other.fs_name;
            }
            if (percent != other.percent) {
                return percent < other.percent;
            }
            return keep_files < other.keep_files;
        }
    };
    std::map<SnapshotKey, std::unique_ptr<uint8_t[]>> snapshots;

    bool in_bounds(size_t addr, size_t len) {
        if ((addr + len) > config.size) {
            LOG_ERR("Out of bounds %zuB access at %zu (total size=%zu)", len,
                    addr, config.size);
            return false;
        }
        return true;
    }

  public:
    Trace trace;
    VirtualNORFlash(const Config &cfg) : Device(cfg), trace(*this) {
        memory = std::make_unique<uint8_t[]>(config.size);
        // "zero" allocated memory (actually set everything to 0xFF)
        phys_chip_erase();
    }

    ~VirtualNORFlash() = default;

    void flip_bit(size_t bit_loc, size_t burst_length) {
        if (burst_length == 1) {
            LOG_DEBUG("flip bit %zu", bit_loc);
            fi.flip_bit(this->memory.get(), config.size, bit_loc);
        } else {
            if (bit_loc + burst_length > config.size * 8) {
                LOG_WARN("burst flip %zu..%zu would be out of bounds at %zu, "
                         "skipping",
                         bit_loc, bit_loc + burst_length - 1, config.size * 8);
                return;
            }
            LOG_DEBUG("flip bits %zu..%zu", bit_loc,
                      bit_loc + burst_length - 1);
            for (size_t i = 0; i < burst_length; i++) {
                fi.flip_bit(this->memory.get(), config.size, bit_loc + i);
            }
        }
    }

    size_t count_free_pages() {
        size_t count = 0;
        for (size_t p = 0; p < config.num_pages(); p++) {
            uint8_t *pg = memory.get() + p * config.page_size;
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

    void dump_bytes(uint8_t *start, size_t len) {
        for (size_t i = 0; i < len; i++) {
            printf("%.2X", start[i]);
            // line break after every 64th byte
            if ((i + 1) % 64 == 0) {
                printf("\n");
            }
        }
    }

    void dump_region(size_t start, size_t len) {
        if (!in_bounds(start, len)) {
            return;
        }

        printf("Dumping %s (size is %zu) %zu at offs %zu\n",
               len == config.page_size ? "page" : "region", len, start / len,
               start);
        dump_bytes(&memory[start], len);
    }

    void take_snapshot(std::string fs_name, size_t percent, bool keep_files) {
        auto snapshot_memory = std::make_unique<uint8_t[]>(config.size);
        std::memcpy(snapshot_memory.get(), memory.get(), config.size);
        snapshots[{fs_name, percent, keep_files}] = std::move(snapshot_memory);
    }

    bool load_snapshot(std::string name, size_t percent, bool keep_files) {
        auto it = snapshots.find({name, percent, keep_files});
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

    virtual int phys_write(size_t start, size_t len, uint8_t *buf) {
        if (!buf) {
            return -1;
        }

        if (!in_bounds(start, len)) {
            return -1;
        }

        // NOTE: we allow writes of unsupported sizes regardless,
        // mostly for NF2FS compatibility (the proper solution
        // would be to split up the writes)
        if (len > config.page_size) {
            LOG_WARN("invalid write size %zu", len);
            (void)0;
            // return -1;
        }

        uint8_t *write_loc = (uint8_t *)(memory.get() + start);

        fi.notify(FI::BEFORE_WRITE, write_loc, buf, len);

        for (size_t i = 0; i < len; i++) {
#if 1
            // SPIFFS expects to be able to write arbitrary bytes
            // and relies on the flash only flipping ones to zeroes,
            // with no change to 0 bits, so we `and` the old and new byte
            write_loc[i] &= buf[i];
#else
            // Check that the write is valid and write byte by byte

            // Byte looks erased, this is fine
            if (write_loc[i] == 0xFF) {
                write_loc[i] = buf[i];
                continue;
            }
            // Check that no zeroes were set to ones. Example:
            //   old  = 0b1101, new  = 0b0011
            //   ~old = 0b0010
            //        & 0b0011
            //        = 0b0010
            // NOTE: It is assumed that every chip supports
            // writing 1->0 without erasing, even if the page has
            // already been written to previously.
            if ((~write_loc[i] & buf[i]) == 0) {
                write_loc[i] = buf[i];
            } else {
                // Don't handle apparently invalid writes
                LOG_WARN("Invalid write to non-erased memory at offs %zu with "
                         "size %lu",
                         start, len);
                LOG_WARN("Byte %zu was 0x%02x and was going to be 0x%02x", i,
                         write_loc[i], buf[i]);
                return -1;
            }
#endif
        }

        fi.notify(FI::AFTER_WRITE, write_loc, buf, len);

        TraceEvent ev = {EV_WRITE, start, len};
        trace.add_event(ev);

        FLAME_SAMPLE();

        return 0;
    }

    virtual int phys_erase(size_t start, size_t len) {
        if (!in_bounds(start, len)) {
            return -1;
        }

        if (len != config.sector_size) {
            LOG_WARN("invalid erase size %zu", len);
            return -1;
        }

        uint8_t *erase_loc = (uint8_t *)(memory.get() + start);

        fi.notify(FI::BEFORE_ERASE, erase_loc, nullptr, len);

        std::memset(erase_loc, 0xFF, len);

        fi.notify(FI::AFTER_ERASE, erase_loc, nullptr, len);

        TraceEvent ev = {EV_ERASE, start, len};
        trace.add_event(ev);

        FLAME_SAMPLE();

        return 0;
    }

    virtual int phys_read(size_t start, size_t len, uint8_t *buf) {
        if (!buf) {
            return -1;
        }

        if (!in_bounds(start, len)) {
            return -1;
        }

        // check ignored, see phys_write for reasoning
        if (len > config.page_size) {
            LOG_WARN("invalid read size %zu", len);
            (void)0;
            // return -1;
        }

        uint8_t *read_loc = (uint8_t *)(memory.get() + start);

        fi.notify(FI::BEFORE_READ, read_loc, buf, len);

        // Copy data from flash into buffer
        std::memcpy(buf, read_loc, len);

        fi.notify(FI::AFTER_READ, read_loc, buf, len);

        TraceEvent ev = {EV_READ, start, len};
        trace.add_event(ev);

        FLAME_SAMPLE();

        return 0;
    }
};

extern "C" {
#include "libfec/rs.h"
}

class VirtualECCNORFlash : public VirtualNORFlash {
  private:
    const Config ecc_config;

    // create a "virtual virtual" flash that has smaller pages and sectors
    // to make space for parity bytes in our "real" flash pages
    static Config make_ecc_config(Config cfg) {
        size_t pages_per_sector = cfg.pages_per_sector();
        size_t num_pages = cfg.num_pages();

        cfg.page_size = KK;
        cfg.sector_size = KK * pages_per_sector;
        cfg.size = KK * num_pages;
        return cfg;
    }

    bool in_bounds(size_t addr, size_t len) {
        if ((addr + len) > ecc_config.size) {
            LOG_ERR("Out of bounds %zuB access at %zu (total size=%zu)", len,
                    addr, ecc_config.size);
            return false;
        }
        return true;
    }

  public:
    // NOTE: Careful! This will not work with file systems like SPIFFS that use
    // in-place updates, because the byte-and-ing will cause corrupt RS
    // parities. The only option is a sector erase before writing.
    // Page-sized updates will work normally.
    VirtualECCNORFlash(const Config &cfg)
        : VirtualNORFlash(cfg), ecc_config(make_ecc_config(cfg)) {
        // FIXME: yaffs header sizes (YAFFS_MAX_NAME_LENGTH,
        // YAFFS_MAX_ALIAS_LENGTH) need to be lower when using KK-sized pages
        init_rs();
        LOG_INFO("RS(%zu, %zu) set up for flash", NN, KK);
    }

    virtual Config get_config(void) override {
        return ecc_config;
    }

    void test_rs() {
        int ret = 0;
        uint8_t data[256];
        memset(data, 0, sizeof(data));
        for (size_t i = 0; i < KK; i++) {
            data[i] = (0x42 + i) % NN;
        }
        dump_bytes(data, 256);
        ret = encode_rs(&data[0], &data[KK]);
        for (int i = 0; i < (NN - KK) / 2; i++) {
            data[i] = i;
        }
        LOG_INFO("after encode (ret %d):", ret);
        dump_bytes(data, 256);
        ret = eras_dec_rs(data, NULL, 0);
        LOG_INFO("after decode (num errors %d):", ret);
        dump_bytes(data, 256);
    }

    int phys_write(size_t start, size_t len, uint8_t *buf) override {
        // check modified page size, which is KK here (223)
        assert(len <= ecc_config.page_size);

        int ret = 0;

        std::vector<uint8_t> enc(config.page_size, 0xFF);
        size_t aligned_start = start, offs = 0;
        // If our write is small, we first need to read the current page
        // contents to calculate the right parity at the end. However, it's
        // almost certain that the new parity would flip zeroes to ones in
        // flash, which would require an erase before.
        if (len < ecc_config.page_size) {
            LOG_WARN("Write < page_size with RS, this will likely cause "
                     "corruption!");
            aligned_start = start - (start % ecc_config.page_size);
            offs = start - aligned_start;
            ret = VirtualNORFlash::phys_read(aligned_start * config.page_size /
                                                 ecc_config.page_size,
                                             config.page_size, enc.data());
            if (ret < 0) {
                return ret;
            }

            ASSERT_RESULT(eras_dec_rs(enc.data(), NULL, 0), >=, 0);
        }

        assert(offs + len <= ecc_config.page_size);
        std::memcpy(enc.data() + (offs), buf, len);
        ASSERT_RESULT(
            encode_rs(&enc.data()[0], &enc.data()[ecc_config.page_size]), ==,
            0);

        // write data and parity
        // NOTE: last byte kept unchanged here (NN = page_size - 1)
        return VirtualNORFlash::phys_write(aligned_start * config.page_size /
                                               ecc_config.page_size,
                                           config.page_size, enc.data());
    }

    int phys_erase(size_t start, size_t len) override {
        assert(len == ecc_config.sector_size);
        return VirtualNORFlash::phys_erase(start * config.sector_size /
                                               ecc_config.sector_size,
                                           config.sector_size);
    }

    int phys_read(size_t start, size_t len, uint8_t *buf) override {
        // check modified page size, which is KK here (223)
        assert(len <= ecc_config.page_size);

        int ret = 0;

        std::vector<uint8_t> dec(config.page_size);
        size_t aligned_start = start, offs = 0;
        if (len < ecc_config.page_size) {
            aligned_start = start - (start % ecc_config.page_size);
            offs = start - aligned_start;
        }
        ret = VirtualNORFlash::phys_read(aligned_start * config.page_size /
                                             ecc_config.page_size,
                                         config.page_size, dec.data());
        if (ret < 0) {
            return ret;
        }

        std::vector<uint8_t> before_dec = dec;
        ASSERT_RESULT(eras_dec_rs(dec.data(), NULL, 0), >=, 0);

        std::memcpy(buf, dec.data() + (offs), len);

        return ret;
    }
};
