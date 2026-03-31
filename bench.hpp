#pragma once

#include <cstdint>
#include <random>

#include "NF2FS/NF2FS_code/NF2FS_rw.h"

#include "fs.hpp"
#include "lfs.hpp"
#include "spiffs.hpp"
#include "nf2fs.hpp"
#include "yaffs.hpp"

#include "util/logger.hpp"
#include "util/malloc_tracker.h"

#define RUN_BENCH_WRAPPED(obj, func, params) do { (obj)->pre(); (obj)->func; (obj)->post(params); } while (0);


struct BenchParams {
    enum access_type {ACC_SEQ, ACC_RAND, ACC_PSEUD};

    const std::string bench_func;

    // preparation
    const size_t prefill = 0;
    const bool keep_prefill = true;
    const bool use_snapshot_if_avail = true;

    const size_t first_size = 1024;
    const size_t its = 4;
    const bool keep_files = true;
    const size_t read_chunk_size = 256;
    const size_t write_chunk_size = 256;
    const access_type read_access_type = ACC_SEQ;
    const access_type write_access_type = ACC_SEQ;

    // output options
    const bool print_malloc_stats = false;

    // Careful, dynamic!
    size_t current_size = 0;
};

class Generic_Bench {
public:
    virtual void set_write_chunk_size(const size_t s) = 0;
    virtual void pre() = 0;
    virtual void post(BenchParams params) = 0;

    virtual void dispatch(BenchParams params) = 0;

    virtual void remount() = 0;

    virtual void fill_fs(const size_t percent, bool keep_files = true) = 0;
    virtual void read_file(const size_t file_size, const char* name = "file") = 0;
    virtual void write_file(const size_t variant, const size_t file_size, const char* name = "file") = 0;
    virtual void write_files(const size_t variant, const size_t file_size, const size_t count) = 0;
    virtual void write_files_parallel(const size_t variant, const size_t file_size, const size_t file_count) = 0;
    virtual void compress_file(const size_t file_size) = 0;
    virtual void open_close_files(const size_t count) = 0;

    virtual void drop_cache() = 0;

    virtual ~Generic_Bench() = default;
};

template <typename FS>
class Bench : public Generic_Bench {
private:
    std::random_device rd;
    std::mt19937 gen;
    std::uniform_int_distribution<uint8_t> dis;
    std::uniform_int_distribution<uint32_t> dis32;

protected:
    Device* dev;
    FS fs;

    int write_file_flags;
    int read_file_flags;
    size_t write_file_chunk_size;

    size_t max_file_size = MiB(64);

    uint8_t gen_byte() {
        return 0x42;
        // return dis(gen);
    }
    uint32_t gen_4_bytes() {
        return dis32(gen);
    }
public:
    Bench(Device* dev) : gen(rd()), dis(0, UINT8_MAX), dis32(0, UINT32_MAX), dev(dev), fs(dev) {}

    void set_write_chunk_size(const size_t s) { write_file_chunk_size = s; }

    void pre() {
        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash)
            flash->reset_statistics();
    }

    void post(BenchParams params) {
        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash) {
            size_t free_pages = flash->count_free_pages();
            printf("%zu, %zu, %zu, %zu, %zu, %zu, %zu, %zu, %zu",
                   params.current_size,
                   flash->total_reads(),
                   flash->total_read_size(),
                   flash->total_writes(),
                   flash->total_write_size(),
                   flash->total_erases(),
                   flash->total_erases() * flash->config.sector_size,
                   flash->config.size / flash->config.page_size - free_pages,
                   flash->config.size - free_pages * flash->config.page_size);
        }
        YAFFS* yaffs = dynamic_cast<YAFFS*>(&fs);
        if (yaffs)
            printf(", %d\n", yaffs_get_n_free_chunks(&yaffs->yaffsdev));
        else
            printf(", 0\n");

        if (params.print_malloc_stats)
            LOG_INFO("memory (after benchmark): current: %zu  peak: %zu", mt_current_bytes(), mt_peak_bytes());
    }

    void dispatch(BenchParams params) {
        size_t file_size = params.current_size;
        std::string func = params.bench_func;
        if (func == "write") {
            write_file(0, file_size);
        } else if (func == "write_parallel") {
            write_files_parallel(0, file_size/4, 4);
        } else if (func == "read") {
            read_file(file_size);
        } else if (func == "compress") {
            compress_file(file_size);
        } else if (func == "open_close") {
            open_close_files(file_size);
        } else {
            LOG_ERR("unimplemented benchmark function %s", func.c_str());
        }
    }

    virtual void remount() {
        fs.remount();
    }

    virtual void fill_fs(const size_t percent, bool keep_files = true) {
        if (!percent)
            return;
        if (!(percent >= 1 && percent < 100)) {
            LOG_ERR("Invalid fill percentage %zu", percent);
        }

        // Fill level as in number of flash bytes that are not 0xFF
        // Approximation for the start, flash is pretty much empty (except for
        // mount metadata)
        size_t fill_level = 0;

        // Taking into account that metadata takes up space, write first file
        // that would get us halfway to the desired fill level
        size_t target_file_size = dev->config.size * percent / 100 / 2;
        target_file_size = std::min(target_file_size, max_file_size);

        size_t file_idx = 0;

        while (fill_level * 100 / dev->config.size < percent) {
            std::string file_name = "filler_file_" + std::to_string(file_idx++);

            write_file(0, target_file_size, file_name.c_str());
            LOG_DEBUG("wrote file '%s' with size %zu B", file_name.c_str(), target_file_size);

            size_t free_pages = dev->count_free_pages();
            fill_level = (dev->config.size - free_pages * dev->config.page_size);
            LOG_DEBUG("current fill level: %zu B (%.3f percent), aka. %zu pages / %zu B free", fill_level, fill_level * 100.0 / dev->config.size, free_pages, free_pages * dev->config.page_size);
            // Next file is half as big as the remaining space to be filled
            target_file_size = (dev->config.size * percent / 100 - fill_level) / 2;
            target_file_size = std::min(target_file_size, max_file_size);
            // We don't need 100% accuracy, so abort if the files we're writing get too small
            if (!target_file_size || target_file_size < dev->config.page_size)
                break;
        }

        if (!keep_files) {
            // reverse order for NF2FS
            // int because (size_t)0-- is > 0
            for (int i = file_idx - 1; i >= 0; i--) {
                std::string file_name = "filler_file_" + std::to_string(i);
                ASSERT_RESULT(fs.remove(file_name.c_str()), >=, 0);
            }

            size_t free_pages = dev->count_free_pages();
            fill_level = (dev->config.size - free_pages * dev->config.page_size);
        }

        LOG_INFO("# Final fill level: %.3f percent, target was %zu", fill_level * 100.0 / dev->config.size, percent);

        fs.sync();
    }

    virtual void read_file(const size_t file_size, const char* name = "file") {
        write_file(0, file_size, name);
        drop_cache();

        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash)
            flash->reset_statistics();

        size_t read_chunk_size = write_file_chunk_size;

        int fd = ASSERT_RESULT_RET(fs.open(name, read_file_flags), >=, 0);

        std::vector<uint8_t> buf(read_chunk_size);
#if 1
        for (off_t pos = 0; pos < (off_t)file_size; pos += read_chunk_size) {
            ASSERT_RESULT(fs.lseek(fd, pos, 0), ==, pos);
            ASSERT_RESULT(fs.read(fd, buf.data(), read_chunk_size), ==, (ssize_t)read_chunk_size);
        }
#else
        for (off_t pos = 0; pos < (off_t)file_size; pos += read_chunk_size) {
            // seek forward two, then back one, and so on
            //         pos 0 1 2 3 4 5 6 7
            // seek_pos 1 2 3 0 5 6 7 4
            off_t seek_pos = ((pos/read_chunk_size) + 1) % 4 == 0 ? pos - 3 * read_chunk_size : pos + read_chunk_size;
            // handle end case
            if (seek_pos >= file_size)
                seek_pos -= 3 * read_chunk_size;

            ASSERT_RESULT(fs.lseek(fd, seek_pos, 0), ==, seek_pos);
            ASSERT_RESULT(fs.read(fd, buf.data(), read_chunk_size), ==, (ssize_t)read_chunk_size);
        }
#endif

        ASSERT_RESULT(fs.close(fd), ==, 0);
    }

    // variant 0 : sequential write from the start
    // variant 1 : sequential write from the back
    // variant 2 : random write
    virtual void write_file(const size_t variant, const size_t file_size, const char* name = "file") {
        int fd = ASSERT_RESULT_RET(fs.open(name, write_file_flags), >=, 0);

        size_t chunk_size = write_file_chunk_size;
        size_t chunks = (file_size + chunk_size-1)/chunk_size;

        std::vector<uint8_t> buffer(chunk_size);
        for (size_t i = 0; i < chunks; i++) {
            // Position in file for writing
            off_t chunk_offset
                = (variant == 0) ? i
                : (variant == 1) ? (chunks-1-i)
                : gen_4_bytes() % chunks;
            off_t byte_offset = chunk_offset * chunk_size;

            // Fill buffer with random data
            for (size_t j = 0; j < chunk_size; j++) {
                buffer[j] = gen_byte();
            }


            ASSERT_RESULT(fs.lseek(fd, byte_offset, 0), ==, byte_offset);

            ASSERT_RESULT(fs.write(fd, buffer.data(), chunk_size), ==, (ssize_t)chunk_size);
        }

        ASSERT_RESULT(fs.fsync(fd), ==, 0);

        ASSERT_RESULT(fs.close(fd), ==, 0);
    }

    virtual void write_files(const size_t variant, const size_t file_size, const size_t count) {
        for (size_t i = 0; i < count; i++) {
            std::string file_name = std::string("file") + std::to_string(i);
            write_file(variant, file_size, file_name.c_str());
        }
    }

    virtual void write_files_parallel(const size_t variant, const size_t file_size, const size_t file_count) {
        std::vector<int> fds(file_count, -1);

        size_t chunk_size = write_file_chunk_size;
        size_t chunks = (file_size + chunk_size-1)/chunk_size;

        for (size_t ci = 0; ci < chunks; ci++) {
            for (size_t fi = 0; fi < file_count; fi++) {
                std::string file_name = std::string("file") + std::to_string(fi);

                if (fds[fi] < 0) {
                    fds[fi] = ASSERT_RESULT_RET(fs.open(file_name.c_str(), write_file_flags), >=, 0);
                }

                std::vector<uint8_t> buffer(chunk_size);
                // Position in file for writing
                off_t chunk_offset
                    = (variant == 0) ? ci
                    : (variant == 1) ? (chunks-1-ci)
                    : gen_4_bytes() % chunks;
                off_t byte_offset = chunk_offset * chunk_size;

                // Fill buffer with random data
                for (size_t j = 0; j < chunk_size; j++) {
                    buffer[j] = gen_byte();
                }

                ASSERT_RESULT(fs.lseek(fds[fi], byte_offset, 0), ==, byte_offset);

                ASSERT_RESULT(fs.write(fds[fi], buffer.data(), chunk_size), ==, (ssize_t)chunk_size);
            }
        }

        // reverse close order for NF2FS
        // int because (size_t)0-- is > 0
        for (int fi = file_count - 1; fi >= 0; fi--) {
            ASSERT_RESULT(fs.fsync(fds[fi]), ==, 0);
            ASSERT_RESULT(fs.close(fds[fi]), ==, 0);
        }
    }

    virtual void compress_file(const size_t file_size) {
        write_file(0, file_size, "file");
        drop_cache();

        VirtualNORFlash* flash = dynamic_cast<VirtualNORFlash*>(dev);
        if (flash)
            flash->reset_statistics();

        size_t read_chunk_size = write_file_chunk_size;
        size_t write_chunk_size = read_chunk_size / 2;

        int read_fd = ASSERT_RESULT_RET(fs.open("file", read_file_flags), >=, 0);
        int write_fd = ASSERT_RESULT_RET(fs.open("file_compr", write_file_flags), >=, 0);

        for (size_t pos = 0; pos < file_size; pos += read_chunk_size) {
            std::vector<uint8_t> buf(read_chunk_size);
            ASSERT_RESULT(fs.lseek(read_fd, pos, 0), ==, (off_t)pos);

            ASSERT_RESULT(fs.read(read_fd, buf.data(), read_chunk_size), ==, (ssize_t)read_chunk_size);

            int byte_offset = pos / read_chunk_size * write_chunk_size;
            ASSERT_RESULT(fs.lseek(write_fd, byte_offset, 0), ==, byte_offset);

            ASSERT_RESULT(fs.write(write_fd, buf.data(), write_chunk_size), ==, (ssize_t)write_chunk_size);
        }

        // For NF2FS: reverse order (FILO) file close
        ASSERT_RESULT(fs.fsync(write_fd), ==, 0);
        ASSERT_RESULT(fs.close(write_fd), ==, 0);

        ASSERT_RESULT(fs.close(read_fd), ==, 0);
    }

    virtual void open_close_files(const size_t count) {
        for (size_t i = 0; i < count; i++) {
            std::string file_name = "file" + std::to_string(i);
            int fd = ASSERT_RESULT_RET(fs.open(file_name.c_str(), write_file_flags), >=, 0);
            ASSERT_RESULT(fs.close(fd), ==, 0);
        }
    }
};

class SPIFFSBench : public Bench<SPIFFS> {
public:
    SPIFFSBench(Device* dev) : Bench(dev) {
        write_file_flags = SPIFFS_O_WRONLY | SPIFFS_O_CREAT | SPIFFS_O_EXCL;
        write_file_chunk_size = fs.cfg.log_page_size;

        read_file_flags = SPIFFS_O_RDONLY;
    }

    void drop_cache() {
        spiffs_cache_init(&fs.fs);
    }
};

class LFSBench : public Bench<LittleFS> {
public:
    LFSBench(Device* dev) : Bench(dev) {
        write_file_flags = LFS_O_WRONLY | LFS_O_CREAT | LFS_O_EXCL;
        write_file_chunk_size = fs.lfs.cfg->prog_size;

        read_file_flags = LFS_O_RDONLY;
    }

    void ls_files(const char* path = "/") {
        LOG_INFO("### listing files in directory '%s'", path);
        lfs_dir_t dir;
        lfs_dir_open(&fs.lfs, &dir, path);
        lfs_info dirinfo;
        while (lfs_dir_read(&fs.lfs, &dir, &dirinfo) != 0) {
            LOG_INFO("dir_read: got name '%s' size %u (type %u)", dirinfo.name, dirinfo.size, dirinfo.type);
        }
        lfs_dir_close(&fs.lfs, &dir);
    }

    // copy pasted from inline functions in lfs.c
    void drop_cache() {
#define LFS_BLOCK_NULL ((lfs_block_t)-1)
        fs.lfs.rcache.block = LFS_BLOCK_NULL;
        memset(fs.lfs.pcache.buffer, 0xff, fs.lfs.cfg->cache_size);
        fs.lfs.pcache.block = LFS_BLOCK_NULL;
    }
};

class NF2FSBench : public Bench<my_NF2FS> {
public:
    NF2FSBench(Device* dev) : Bench(dev) {
        write_file_flags = O_WRONLY | O_CREAT | O_EXCL;
        write_file_chunk_size = fs.NF2FS_cfg.prog_size;

        read_file_flags = O_RDONLY;

        // Approximation, it's actually slightly less than 10MiB (40840 * 256)
        max_file_size = MiB(9);
    }

    void drop_cache() {
        NF2FS_cache_flush(&fs.NF2FS, fs.NF2FS.pcache);
        NF2FS_cache_one(&fs.NF2FS, fs.NF2FS.pcache);
        NF2FS_cache_one(&fs.NF2FS, fs.NF2FS.rcache);
    }
};

extern "C" {
int yaffs_cache_init(struct yaffs_dev *dev);
void yaffs_cache_deinit(struct yaffs_dev *dev);
}
class YAFFSBench : public Bench<YAFFS> {
public:
    YAFFSBench(Device* dev) : Bench(dev) {
        write_file_flags = O_WRONLY | O_CREAT | O_EXCL;
        write_file_chunk_size = fs.param->total_bytes_per_chunk;

        read_file_flags = O_RDONLY;
    }

    // de-init to free allocated cache memory, before init (re)allocates
    void drop_cache() {
        yaffs_cache_deinit(&fs.yaffsdev);
        yaffs_cache_init(&fs.yaffsdev);
    }
};


inline Generic_Bench* make_bench(std::string bench_type, Device* flash) {
    Generic_Bench* bench;
    if (bench_type == "SPIFFS") {
        bench = new SPIFFSBench(flash);
    } else if (bench_type == "NF2FS") {
        bench = new NF2FSBench(flash);
    } else if (bench_type == "YAFFS") {
        bench = new YAFFSBench(flash);
    } else {
        if (bench_type != "LFS")
            LOG_WARN("Unknown bench_type '%s', using 'LFS' instead", bench_type.c_str());
        bench = new LFSBench(flash);
    }
    assert(bench != nullptr);
    return bench;
}
