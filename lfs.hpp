#pragma once

#include "fs.hpp"
#include "util/logger.hpp"

#include "lfs.h"

class LittleFS : public Filesystem {
  private:
    Fildes fds;

    int flash_flush() {
        return 0;
    }

    static int flash_read(const struct lfs_config *cfg, lfs_block_t block,
                          lfs_off_t off, void *buffer, lfs_size_t size) {
        Device *dev = ((LittleFS *)cfg->context)->dev;

        // block = sector ID, off = multiple of PAGE_SIZE byte offset
        size_t start = block * dev->get_config().sector_size + off;
        return dev->phys_read(start, size, (uint8_t *)buffer);
    }

    static int flash_prog(const struct lfs_config *cfg, lfs_block_t block,
                          lfs_off_t off, const void *buffer, lfs_size_t size) {
        Device *dev = ((LittleFS *)cfg->context)->dev;

        // block = sector ID, off = multiple of PAGE_SIZE byte offset
        size_t start = block * dev->get_config().sector_size + off;
        return dev->phys_write(start, size, (uint8_t *)buffer);
    }

    static int flash_erase(const struct lfs_config *cfg, lfs_block_t block) {
        Device *dev = ((LittleFS *)cfg->context)->dev;

        // NOTE: All erases should be "block" (sector) size
        size_t start = block * dev->get_config().sector_size;
        return dev->phys_erase(start, dev->get_config().sector_size);
    }

    static int flash_sync(const struct lfs_config *cfg) {
        (void)cfg;
        // NOTE: flash_sync() is a nop (as long as the device has no page
        // buffer)
        return 0;
    }

  public:
    lfs_t lfs;
    struct lfs_config cfg = {};

    LittleFS(Device *dev) : Filesystem(dev) {
        oflags = {
            .sim_O_APPEND = LFS_O_APPEND,
            .sim_O_CREAT = LFS_O_CREAT,
            .sim_O_EXCL = LFS_O_EXCL,
            // .sim_O_SYNC = ,
            .sim_O_RDONLY = LFS_O_RDONLY,
            .sim_O_WRONLY = LFS_O_WRONLY,
            .sim_O_RDWR = LFS_O_RDWR,
        };

        seekflags = {
            .sim_SEEK_SET = LFS_SEEK_SET,
            .sim_SEEK_CUR = LFS_SEEK_CUR,
            .sim_SEEK_END = LFS_SEEK_END,
        };

        cfg.context = this;
        cfg.read = flash_read;
        cfg.prog = flash_prog;
        cfg.erase = flash_erase;
        cfg.sync = flash_sync;
        cfg.read_size = dev->get_config().page_size;
        cfg.prog_size = dev->get_config().page_size;
        cfg.block_size = dev->get_config().sector_size;
        cfg.block_count = dev->get_config().num_sectors();
        cfg.block_cycles = -1; // -1 to disable
        cfg.cache_size = dev->get_config().page_size;
        cfg.lookahead_size = dev->get_config().sector_size;
        cfg.compact_thresh = 0;
        cfg.inline_max = 0;

        lfs.cfg = &cfg;
    }

    ~LittleFS() {
    }

    void print_mem_sizes() {
        LOG_INFO("sizeof(lfs): %zu, sizeof(cfg): %zu, sizeof(lfs_file_t): %zu",
                 sizeof(lfs), sizeof(cfg), sizeof(lfs_file_t));
    }

    bool just_unmounted = false;

    int mount() {
        int mount_ret = lfs_mount(&lfs, &cfg);
        if (mount_ret != 0) {
            int format_ret = lfs_format(&lfs, &cfg);
            if (format_ret != 0) {
                return format_ret;
            }
            mount_ret = lfs_mount(&lfs, &cfg);
        }
        return mount_ret;
    }

    int unmount() {
        return ASSERT_RESULT_RET(lfs_unmount(&lfs), ==, 0);
    }

    int open(const char *pathname, int oflag) {
        lfs_file_t *file = new lfs_file_t;
        int ret = lfs_file_open(&lfs, file, pathname, oflag);
        if (ret < 0) {
            delete file;
            return ret;
        } else {
            return fds.add_fd(file, pathname);
        }
    }

    int close(int fd) {
        lfs_file_t *file = (lfs_file_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        int ret = lfs_file_close(&lfs, file);
        delete file;
        fds.rm_fd(fd);
        return ret;
    }

    int mkdir(const char *path, mode_t mode) {
        return lfs_mkdir(&lfs, path);
    }

    ssize_t read(int fd, void *buf, size_t count) {
        lfs_file_t *file = (lfs_file_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        return lfs_file_read(&lfs, file, buf, count);
    }

    ssize_t write(int fd, const void *buf, size_t count) {
        lfs_file_t *file = (lfs_file_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        return lfs_file_write(&lfs, file, buf, count);
    }

    off_t lseek(int fd, off_t offset, int whence) {
        lfs_file_t *file = (lfs_file_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        return lfs_file_seek(&lfs, file, offset, whence);
    }

    int remove(const char *path) {
        int ret = lfs_remove(&lfs, path);
        return ret;
    }

    int fsync(int fd) {
        lfs_file_t *file = (lfs_file_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        return lfs_file_sync(&lfs, file);
    }
};
