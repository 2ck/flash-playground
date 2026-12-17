#pragma once

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "fi.hpp"
#include "util/logger.hpp"

struct Config {
    size_t size;
    size_t page_size;
    size_t sector_size;
    enum gran { BYTE_WISE, PAGE_WISE } read_granularity, write_granularity;

    size_t num_pages() const {
        assert(page_size != 0);
        return size / page_size;
    }

    size_t num_sectors() const {
        assert(sector_size != 0);
        return size / sector_size;
    }

    size_t pages_per_sector() const {
        assert(page_size != 0);
        return sector_size / page_size;
    }

    Config(size_t sz, size_t pg_sz, size_t sec_sz, gran r_g, gran w_g)
        : size(sz), page_size(pg_sz), sector_size(sec_sz),
          read_granularity(r_g), write_granularity(w_g) {
    }
};

class Device {
  protected:
    Config config;

  public:
    virtual Config get_config(void) {
        return config;
    }

    FI fi;

    Device() = delete;
    Device(const Config &cfg) : config(cfg) {
    }

    void print_config() {
        LOG_INFO("Flash size: %lu Bytes (2^%.0f)", config.size,
                 log2(config.size));
        LOG_INFO("Number of pages (%zu B): %zu (2^%.0f)", config.page_size,
                 config.num_pages(), log2(config.num_pages()));
        LOG_INFO("Number of sectors (%zu B): %zu (2^%.0f)", config.sector_size,
                 config.num_sectors(), log2(config.num_sectors()));
        LOG_INFO("Supports %s-wise reads and %s-wise writes",
                 config.read_granularity == Config::BYTE_WISE ? "byte" : "page",
                 config.write_granularity == Config::BYTE_WISE ? "byte"
                                                               : "page");
    }

    virtual void take_snapshot(std::string fs_name, size_t percent,
                               bool keep_files) {
    }
    virtual bool load_snapshot(std::string fs_name, size_t percent,
                               bool keep_files) {
        return false;
    }

    virtual size_t count_free_pages() = 0;

    virtual void phys_chip_erase() = 0;

    virtual int phys_write(size_t start, size_t len, uint8_t *buf) = 0;

    virtual int phys_erase(size_t start, size_t len) = 0;

    virtual int phys_read(size_t start, size_t len, uint8_t *buf) = 0;
};
