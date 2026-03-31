#pragma once

#include "util/logger.hpp"
#include "fs.hpp"

#include "lfs.h"

class LittleFS : public Filesystem {
private:
    Fildes fds;

    int flash_flush() { return 0; }

    static int flash_read(const struct lfs_config *cfg, lfs_block_t block,
            lfs_off_t off, void *buffer, lfs_size_t size) {
        Device* dev = ((LittleFS*)cfg->context)->dev;

        // block = sector ID, off = multiple of PAGE_SIZE byte offset
        size_t start = block * dev->config.sector_size + off;
        return dev->phys_read(start, size, (uint8_t*)buffer);
    }

    static int flash_prog(const struct lfs_config *cfg, lfs_block_t block,
            lfs_off_t off, const void *buffer, lfs_size_t size) {
        Device* dev = ((LittleFS*)cfg->context)->dev;

        // block = sector ID, off = multiple of PAGE_SIZE byte offset
        size_t start = block * dev->config.sector_size + off;
        return dev->phys_write(start, size, (uint8_t*)buffer);
    }

    static int flash_erase(const struct lfs_config *cfg, lfs_block_t block) {
        Device* dev = ((LittleFS*)cfg->context)->dev;

        // NOTE: All erases should be "block" (sector) size
        size_t start = block * dev->config.sector_size;
        return dev->phys_erase(start, dev->config.sector_size);
    }

    static int flash_sync(const struct lfs_config *cfg) {
        (void)cfg;
        // NOTE: flash_sync() is a nop (as long as the device has no page buffer)
        return 0;
    }
public:
    lfs_t lfs;
    struct lfs_config cfg = {};

    LittleFS(Device* dev) : Filesystem(dev) {
        cfg.context            = this;
        cfg.read               = flash_read;
        cfg.prog               = flash_prog;
        cfg.erase              = flash_erase;
        cfg.sync               = flash_sync;
        cfg.read_size          = dev->config.page_size;
        cfg.prog_size          = dev->config.page_size;
        cfg.block_size         = dev->config.sector_size;
        cfg.block_count        = dev->config.num_sectors();
        cfg.block_cycles       = -1; // -1 to disable
        cfg.cache_size         = dev->config.page_size;
        cfg.lookahead_size     = dev->config.sector_size;
        cfg.compact_thresh     = 0;
        cfg.inline_max         = 0;

        ASSERT_RESULT(lfs_format(&lfs, &cfg), ==, 0);
        ASSERT_RESULT(lfs_mount(&lfs, &cfg), ==, 0);
    }

    ~LittleFS() {
        ASSERT_RESULT(lfs_unmount(&lfs), ==, 0);
    }

    void print_mem_sizes() {
        LOG_INFO("sizeof(lfs): %zu, sizeof(cfg): %zu, sizeof(lfs_file_t): %zu", sizeof(lfs), sizeof(cfg), sizeof(lfs_file_t));
    }

    void remount() {
        ASSERT_RESULT(lfs_unmount(&lfs), ==, 0);

        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash)
            flash->reset_statistics();

        ASSERT_RESULT(lfs_mount(&lfs, &cfg), ==, 0);
    }

    int open(const char* pathname, int oflag) {
        lfs_file_t* file = new lfs_file_t;
        int ret = lfs_file_open(&lfs, file, pathname, oflag);
        if (ret < 0) {
            delete file;
            return ret;
        } else {
            return fds.add_fd(file, pathname);
        }
    }

    int close(int fd) {
        lfs_file_t* file = (lfs_file_t*)fds.get_filp(fd);
        if (!file)
            return -1;

        int ret = lfs_file_close(&lfs, file);
        delete file;
        fds.rm_fd(fd);
        return ret;
    }

    ssize_t read(int fd, void* buf, size_t count) {
        lfs_file_t* file = (lfs_file_t*)fds.get_filp(fd);
        if (!file)
            return -1;
        
        return lfs_file_read(&lfs, file, buf, count);
    }

    ssize_t write(int fd, const void* buf, size_t count) {
        lfs_file_t* file = (lfs_file_t*)fds.get_filp(fd);
        if (!file)
            return -1;
        
        return lfs_file_write(&lfs, file, buf, count);
    }

    off_t lseek(int fd, off_t offset, int whence) {
        lfs_file_t* file = (lfs_file_t*)fds.get_filp(fd);
        if (!file)
            return -1;

        return lfs_file_seek(&lfs, file, offset, whence);
    }

    int remove(const char* path) {
        int ret = lfs_remove(&lfs, path);
        fds.rm_fd(path);
        return ret;
    }

    int fsync(int fd) {
        lfs_file_t* file = (lfs_file_t*)fds.get_filp(fd);
        if (!file)
            return -1;

        return lfs_file_sync(&lfs, file);
    }
};
