#pragma once

#include "fs.hpp"

extern "C" {
#include "NF2FS.h"
}

class my_NF2FS : public Filesystem {
  private:
    Fildes fds;

    static int flash_sync(const struct NF2FS_config *c) {
        LOG_ERR("function unimplemented");
        return -1;
    }

    static int flash_read(const struct NF2FS_config *c, NF2FS_size_t sector,
                          NF2FS_off_t off, void *buffer, NF2FS_size_t size) {
        Device *dev = ((my_NF2FS *)c->user_data)->dev;

        size_t start = sector * dev->get_config().sector_size + off;
        if (dev->phys_read(start, size, (uint8_t *)buffer)) {
            return NF2FS_ERR_IO;
        }

        return NF2FS_ERR_OK;
    }

    static int flash_prog(const struct NF2FS_config *c, NF2FS_size_t sector,
                          NF2FS_off_t off, void *buffer, NF2FS_size_t size) {
        Device *dev = ((my_NF2FS *)c->user_data)->dev;

        size_t start = sector * dev->get_config().sector_size + off;
        if (dev->phys_write(start, size, (uint8_t *)buffer)) {
            return NF2FS_ERR_IO;
        }

        return NF2FS_ERR_OK;
    }

    static int flash_erase(const struct NF2FS_config *c, NF2FS_size_t sector) {
        Device *dev = ((my_NF2FS *)c->user_data)->dev;

        size_t start = sector * dev->get_config().sector_size;
        if (dev->phys_erase(start, dev->get_config().sector_size)) {
            return NF2FS_ERR_IO;
        }

        return NF2FS_ERR_OK;
    }

  public:
    NF2FS_t NF2FS = {};
    NF2FS_config_t NF2FS_cfg = {};

    my_NF2FS(Device *dev) : Filesystem(dev) {
        seekflags = {
            .sim_SEEK_SET = NF2FS_SEEK_SET,
            .sim_SEEK_CUR = NF2FS_SEEK_CUR,
            .sim_SEEK_END = NF2FS_SEEK_END,
        };

        NF2FS_cfg = {
            .read = flash_read,
            .prog = flash_prog,
            .erase = flash_erase,
            .sync = flash_sync,

            .read_size = static_cast<NF2FS_size_t>(dev->get_config().page_size),
            .prog_size = static_cast<NF2FS_size_t>(dev->get_config().page_size),
            .sector_size =
                static_cast<NF2FS_size_t>(dev->get_config().sector_size),
            .sector_count =
                static_cast<NF2FS_size_t>(dev->get_config().num_sectors()),
            .cache_size =
                static_cast<NF2FS_size_t>(dev->get_config().page_size),
            .region_cnt = 64,
            .name_max = 255,
            .file_max = NF2FS_FILE_MAX_SIZE,

            .user_data = this,
        };
    }

    int mount() {
        return NF2FS_mount(&NF2FS, &NF2FS_cfg);
    }

    int unmount() {
        return NF2FS_unmount(&NF2FS);
    }

    // NOTE: we assume we get only files, not directories
    int open(const char *pathname, int oflag) {
        // NF2FS allocates memory for the file pointer
        NF2FS_file_ram_t *file = nullptr;

        int ret = NF2FS_file_open(&NF2FS, &file, (char *)pathname, oflag);
        if (ret < 0) {
            return ret;
        } else {
            int fd = fds.add_fd(file, pathname);
            return fd;
        }
    }

    int close(int fd) {
        NF2FS_file_ram_t *file = (NF2FS_file_ram_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        int ret = NF2FS_file_close(&NF2FS, file);
        // NOTE: NF2FS already freed the file pointer
        fds.rm_fd(fd);
        return ret;
    }

    ssize_t read(int fd, void *buf, size_t count) {
        NF2FS_file_ram_t *file = (NF2FS_file_ram_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        int ret = NF2FS_file_read(&NF2FS, file, buf, count);
        return ret ? ret : count;
    }

    ssize_t write(int fd, const void *buf, size_t count) {
        NF2FS_file_ram_t *file = (NF2FS_file_ram_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        // returns 0 on success or a negative error
        int ret = NF2FS_file_write(&NF2FS, file, (void *)buf, count);
        return ret ? ret : count;
    }

    off_t lseek(int fd, off_t offset, int whence) {
        NF2FS_file_ram_t *file = (NF2FS_file_ram_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        // returns 0 on success or a negative error
        int ret = NF2FS_file_seek(&NF2FS, file, offset, whence);
        return ret ? ret : offset;
    }

    int remove(const char *path) {
        NF2FS_file_ram_t *file;
        // NOTE: NF2FS_file_open ignores flags
        ASSERT_RESULT(
            NF2FS_file_open(&NF2FS, &file, const_cast<char *>(path), 0), ==,
            NF2FS_ERR_OK);
        ASSERT_RESULT(NF2FS_file_delete(&NF2FS, file), ==, NF2FS_ERR_OK);
        fds.rm_fd(path);
        return 0;
    }

    int fsync(int fd) {
        NF2FS_file_ram_t *file = (NF2FS_file_ram_t *)fds.get_filp(fd);
        if (!file) {
            return -1;
        }

        return NF2FS_file_sync(&NF2FS, file);
    }
};
