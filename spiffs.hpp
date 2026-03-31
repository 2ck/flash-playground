#pragma once

#include "fs.hpp"

extern "C" {
#include "spiffs.h"
#include "spiffs_nucleus.h"
}

class SPIFFS : public Filesystem {
private:
    int flash_flush() { return 0; }

    static int32_t flash_read(spiffs_t* fs, uint32_t addr, uint32_t size, uint8_t* dst) {
        Device* dev = ((SPIFFS*)fs->user_data)->dev;

        // easy condition, simple aligned page read
        if (size == dev->config.page_size && addr % dev->config.page_size == 0) {
            dev->phys_read(addr, size, dst);
            return SPIFFS_OK;
        }

        // addr and size could be arbitrary (also across page boundaries)
        // though in practice this doesn't seem to be the case
        if (size <= dev->config.page_size) {
            size_t start_page = addr / dev->config.page_size;
            // n bytes includes the start, so n - 1
            size_t end_page = (addr + size - 1) / dev->config.page_size;
            if (start_page == end_page) {
                dev->phys_read(addr, size, dst);
                return SPIFFS_OK;
            }
        }

        LOG_ERR("spiffs: unhandled read, addr:%u size:%u dst:0x%p", addr, size, (void*)dst);
        return SPIFFS_ERR_NOT_READABLE;
    }

    static int32_t flash_prog(spiffs_t* fs, uint32_t addr, uint32_t size, uint8_t* src) {
        Device* dev = ((SPIFFS*)fs->user_data)->dev;

        if (size == dev->config.page_size && addr % dev->config.page_size == 0) {
            dev->phys_write(addr, size, src);
            return SPIFFS_OK;
        }

        if (size <= dev->config.page_size) {
            size_t start_page = addr / dev->config.page_size;
            size_t end_page = (addr + size - 1) / dev->config.page_size;
            if (start_page == end_page) {
                dev->phys_write(addr, size, src);
                return SPIFFS_OK;
            }
        }

        LOG_ERR("spiffs: unhandled write, addr:%u size:%u dst:0x%p", addr, size, (void*)src);
        return SPIFFS_ERR_NOT_WRITABLE;
    }

    static int32_t flash_erase(spiffs_t* fs, uint32_t addr, uint32_t size) {
        Device* dev = ((SPIFFS*)fs->user_data)->dev;

        dev->phys_erase(addr, size);
        return SPIFFS_OK;
    }

public:
    spiffs fs;
    spiffs_config cfg = {};

    std::vector<uint8_t> work_buf, cache_buf;
    uint8_t spiffs_fds[sizeof(spiffs_fd)*16];

    SPIFFS(Device* dev) : Filesystem(dev) {
        work_buf.resize(dev->config.page_size * 2);
        cache_buf.resize((dev->config.page_size + 32) * 4);

        cfg.phys_size = dev->config.size;
        cfg.phys_addr = 0; // start address
        cfg.phys_erase_block = dev->config.sector_size;
        cfg.log_block_size = dev->config.sector_size;
        cfg.log_page_size = dev->config.page_size;

        cfg.hal_read_f = flash_read;
        cfg.hal_write_f = flash_prog;
        cfg.hal_erase_f = flash_erase;

        fs.user_data = this;

        ASSERT_RESULT(SPIFFS_mount(&fs,
                                   &cfg,
                                   work_buf.data(),
                                   spiffs_fds,
                                   sizeof(spiffs_fds),
                                   cache_buf.data(),
                                   cache_buf.size(),
                                   0),
                      ==, 0);
    }

    ~SPIFFS() {
        SPIFFS_unmount(&fs);
    }

    void print_mem_sizes() {
        LOG_INFO("spiffs: fs: %zu, cfg: %zu, fds: %zu, work_buf: %zu, cache_buf: %zu",
                 sizeof(fs), sizeof(cfg), sizeof(spiffs_fds), work_buf.size(), cache_buf.size());
    }

    void remount() {
        SPIFFS_unmount(&fs);

        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash)
            flash->reset_statistics();

        ASSERT_RESULT(SPIFFS_mount(&fs,
                                   &cfg,
                                   work_buf.data(),
                                   spiffs_fds,
                                   sizeof(spiffs_fds),
                                   cache_buf.data(),
                                   cache_buf.size(),
                                   0),
                      ==, 0);
    }

    int open(const char* pathname, int oflag) {
        // TODO: proper flag handling?
        return SPIFFS_open(&fs, pathname, oflag, 0);
    }

    int creat(const char* pathname, mode_t mode) {
        return SPIFFS_creat(&fs, pathname, mode);
    }

    int close(int fd) {
        return SPIFFS_close(&fs, fd);
    }

    ssize_t read(int fd, void* buf, size_t count) {
        return SPIFFS_read(&fs, fd, buf, count);
    }

    ssize_t write(int fd, const void* buf, size_t count) {
        return SPIFFS_write(&fs, fd, (void*)buf, count);
    }

    off_t lseek(int fd, off_t offset, int whence) {
        return SPIFFS_lseek(&fs, fd, offset, whence);
    }

    int remove(const char* path) {
        return SPIFFS_remove(&fs, path);
    }

    int fsync(int fd) {
        // may return 0 or the number of bytes flushed
        return SPIFFS_fflush(&fs, fd) >= 0 ? 0 : -1;
    }
};
