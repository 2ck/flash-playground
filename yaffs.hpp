#pragma once

#include "fs.hpp"
#include "util/logger.hpp"

#include <cassert>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

extern "C" {
#include "yaffs_guts.h"
void yaffs_remove_device(struct yaffs_dev *dev);
int yaffs_abort_bug;
}

class YAFFS : public Filesystem {
  private:
    static int flash_read(struct yaffs_dev *yaffsdev, int nand_chunk,
                          uint8_t *data, int data_len, uint8_t *oob,
                          int oob_len, enum yaffs_ecc_result *ecc_result) {
        if (oob_len != 0) {
            LOG_WARN("yaffsdev %p, nand_chunk %d, datap %p, data_len %d, oob "
                     "%p, oob_len %d, ecc_result %p",
                     (void *)yaffsdev, nand_chunk, (void *)data, data_len,
                     (void *)oob, oob_len, (void *)ecc_result);
        }

        // don't do ECC, just act like everything is fine
        *ecc_result = YAFFS_ECC_RESULT_NO_ERROR;
        Device *dev = ((YAFFS *)yaffsdev->driver_context)->dev;
        return dev->phys_read(nand_chunk *
                                  yaffsdev->param.total_bytes_per_chunk,
                              data_len, data)
                   ? YAFFS_FAIL
                   : YAFFS_OK;
    }

    static int flash_prog(struct yaffs_dev *yaffsdev, int nand_chunk,
                          const uint8_t *data, int data_len, const uint8_t *oob,
                          int oob_len) {
        if (oob_len != 0) {
            LOG_WARN("yaffsdev %p, nand_chunk %d, datap %p, data_len %d, oob "
                     "%p, oob_len %d",
                     (void *)yaffsdev, nand_chunk, (void *)data, data_len,
                     (void *)oob, oob_len);
        }

        Device *dev = ((YAFFS *)yaffsdev->driver_context)->dev;
        return dev->phys_write(nand_chunk *
                                   yaffsdev->param.total_bytes_per_chunk,
                               data_len, (uint8_t *)data)
                   ? YAFFS_FAIL
                   : YAFFS_OK;
    }

    static int flash_erase(struct yaffs_dev *yaffsdev, int blockNumber) {
        Device *dev = ((YAFFS *)yaffsdev->driver_context)->dev;
        return dev->phys_erase(blockNumber * dev->get_config().sector_size,
                               dev->get_config().sector_size)
                   ? YAFFS_FAIL
                   : YAFFS_OK;
    }

    // NOTE: there are no bad blocks for now
    static int check_bad(struct yaffs_dev *yaffsdev, int block_no) {
        return YAFFS_OK;
    }

    static int mark_bad(struct yaffs_dev *yaffsdev, int block_no) {
        return YAFFS_OK;
    }

  public:
    yaffs_dev yaffsdev = {};
    yaffs_param *param;
    yaffs_driver *drv;

    YAFFS(Device *dev) : Filesystem(dev) {
        oflags = {
            .sim_O_APPEND = 02000,
            .sim_O_CREAT = 0100,
            .sim_O_EXCL = 0200,
            // .sim_O_SYNC = ,
            .sim_O_RDONLY = 00,
            .sim_O_WRONLY = 01,
            .sim_O_RDWR = 02,
        };

        yaffs_abort_bug = 0;

        param = &yaffsdev.param;
        drv = &yaffsdev.drv;

        // for NOR with no spare area
        param->inband_tags = 1;
        param->is_yaffs2 = 1;

        param->name = "";
        // NOTE: Take care that struct yaffs_obj_hdr must fit into page_size -
        // tag_bytes. YAFFS_MAX_NAME_LENGTH and YAFFS_MAX_ALIAS_LENGTH may need
        // to be adapted in direct/yaffs_guts.h
        param->total_bytes_per_chunk = dev->get_config().page_size;
        param->chunks_per_block =
            dev->get_config().sector_size / dev->get_config().page_size;
        param->n_reserved_blocks = 2;
        param->n_caches = 10;
        param->start_block = 0;
        param->end_block = dev->get_config().num_sectors() - 1;
        param->use_nand_ecc = 0; // no on-chip ECC
        param->disable_soft_del = 0;

        drv->drv_read_chunk_fn = flash_read;
        drv->drv_write_chunk_fn = flash_prog;
        drv->drv_erase_fn = flash_erase;
        drv->drv_mark_bad_fn = mark_bad;
        drv->drv_check_bad_fn = check_bad;

        yaffsdev.driver_context = (void *)this;

        yaffs_add_device(&yaffsdev);
    }

    ~YAFFS() {
        yaffs_remove_device(&yaffsdev);
    }

    int mount() {
        return yaffs_mount_reldev(&yaffsdev);
    }

    int unmount() {
        return yaffs_unmount_reldev(&yaffsdev);
    }

    int open(const char *pathname, int oflag) {
        // last parameters are for permissions
        return yaffs_open(pathname, oflag, S_IREAD | S_IWRITE);
    }

    int close(int fd) {
        return yaffs_close(fd);
    }

    int mkdir(const char *path, mode_t mode) {
        return yaffs_mkdir(path, mode);
    }

    ssize_t read(int fd, void *buf, size_t count) {
        return yaffs_read(fd, buf, count);
    }

    ssize_t write(int fd, const void *buf, size_t count) {
        return yaffs_write(fd, buf, count);
    }

    off_t lseek(int fd, off_t offset, int whence) {
        return yaffs_lseek(fd, offset, whence);
    }

    int remove(const char *pathname) {
        return yaffs_unlink(pathname);
    }

    int fsync(int fd) {
        return yaffs_fsync(fd);
    }

    void sync(void) {
        yaffs_sync_reldev(&yaffsdev);
    }
};
