#pragma once

#include "fs.hpp"
#include "util/logger.hpp"

#include "r2f2.h"
#include "r2f2_metadata.h"

#ifndef MIN
#  define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif

class R2F2 : public Filesystem {
  private:
    static r2f2_ret flash_read(r2f2_fs_t *fs, uint32_t addr, uint32_t len,
                               void *buf) {
        Device *dev = (Device *)fs->cfg->user_ctx;

        int ret;
        uint32_t total_read = 0;
        while (total_read < len) {
            uint8_t *buf_pos = (uint8_t *)buf + total_read;
            uint32_t cur_addr = addr + total_read;
            uint32_t to_read = MIN(len, fs->cfg->geom.page_size);
            ret = dev->phys_read(cur_addr, to_read, buf_pos);
            if (ret != 0) {
                return (r2f2_ret)ret;
            }
            total_read += to_read;
        }
        return RET_OK;
    }
    static r2f2_ret flash_write(r2f2_fs_t *fs, uint32_t addr, uint32_t len,
                                void *buf) {
        Device *dev = (Device *)fs->cfg->user_ctx;

        int ret;
        uint32_t total_written = 0;
        while (total_written < len) {
            uint8_t *buf_pos = (uint8_t *)buf + total_written;
            uint32_t cur_addr = addr + total_written;
            uint32_t to_write = MIN(len, fs->cfg->geom.page_size);
            ret = dev->phys_write(cur_addr, to_write, buf_pos);
            if (ret != 0) {
                return (r2f2_ret)ret;
            }
            total_written += to_write;
        }
        return RET_OK;
    }
    static r2f2_ret flash_erase(r2f2_fs_t *fs, uint32_t addr, uint32_t len) {
        Device *dev = (Device *)fs->cfg->user_ctx;

        return (r2f2_ret)dev->phys_erase(addr, len);
    }
    static r2f2_ret flash_chiperase(r2f2_fs_t *fs) {
        Device *dev = (Device *)fs->cfg->user_ctx;

        dev->phys_chip_erase();
        return RET_OK;
    }

  public:
    r2f2_fs_t fs = {0};
    r2f2_cfg_t cfg = {0};

    R2F2(Device *dev) : Filesystem(dev) {
        cfg = {
            .user_ctx = dev,
            .flash_read = flash_read,
            .flash_write = flash_write,
            .flash_erase = flash_erase,
            .flash_chiperase = flash_chiperase,
            .geom =
                {
                    .page_size = (uint16_t)dev->get_config().page_size,
                    .block_size = (uint16_t)dev->get_config().sector_size,
                    .num_blocks = (uint32_t)dev->get_config().num_sectors(),
                },
        };

        fs.cfg = &cfg;
    }

    ~R2F2() {
    }

    int mount() {
        r2f2_ret ret = r2f2_mount(&fs);
        if (ret != RET_OK) {
            ret = r2f2_format(&fs);
            if (ret != RET_OK) {
                return ret;
            }
            return r2f2_mount(&fs);
        } else {
            return ret;
        }
    }

    int unmount() {
        return r2f2_unmount(&fs);
    }

    int open(const char *pathname, int oflag) {
        return r2f2_open(&fs, pathname, oflag);
    }

    int close(int fd) {
        return r2f2_close(&fs, fd);
    }

    int mkdir(const char *path, mode_t mode) {
        (void)mode;
        return r2f2_mkdir(&fs, path);
    }

    ssize_t read(int fd, void *buf, size_t count) {
        return r2f2_read(&fs, fd, buf, count);
    }

    ssize_t write(int fd, const void *buf, size_t count) {
        return r2f2_write(&fs, fd, buf, count);
    }

    off_t lseek(int fd, off_t offset, int whence) {
        return r2f2_lseek(&fs, fd, offset, whence);
    }

    int remove(const char *path) {
        return r2f2_remove(&fs, path);
    }

    int fsync(int fd) {
        return r2f2_fsync(&fs, fd);
    }
};
