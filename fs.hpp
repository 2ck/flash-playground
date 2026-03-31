#pragma once

#include "flash.hpp"

class Filesystem {
protected:
    Device* dev;
public:
    Filesystem(Device* dev) : dev(dev) {}

    virtual void remount() { return; }

    // some POSIX functions
    virtual int open(const char* pathname, int oflag) { return -1; }
    virtual int creat(const char* pathname, mode_t mode) { return -1; }
    virtual int close(int fd) { return -1; }
    virtual ssize_t read(int fd, void* buf, size_t count) { return -1; }
    virtual ssize_t write(int fd, const void* buf, size_t count) { return -1; }
    virtual off_t lseek(int fd, off_t offset, int whence) { return -1; }
    virtual int remove(const char* pathname) { return -1; }
    virtual int fsync(int fd) { return -1; }
    virtual void sync(void) { return; }
};

// Forwards every written byte directly to the flash interface
class NullFS : public Filesystem {
private:
    size_t global_next_byte_idx = 0;

    int flash_flush() { return -1; }
public:
    using Filesystem::Filesystem;

    void write_bytes(uint8_t* buf, size_t len) {
        for (size_t i = 0; i < len; i++) {
            dev->phys_write(global_next_byte_idx++, 1, &buf[i]);
        }
    }
};

// For file systems that work with file pointers instead of fds
class Fildes {
private:
    struct fd_map_entry {void* filp; std::string path;};
    std::vector<struct fd_map_entry> fd_map;
public:
    Fildes(size_t count = (1 << 16)) {
        fd_map.resize(count);
    }

    int add_fd(void* filp, const char* path) {
        for (size_t idx = 0; idx < fd_map.size(); idx++) {
            if (fd_map[idx].filp == nullptr) {
                fd_map[idx].filp = filp;
                fd_map[idx].path = std::string(path);
                return idx;
            }
        }
        LOG_WARN("no free space in fd_map for file '%s' (%p)", path, filp);
        return -1;
    }

    // returns pointer to be freed where the type is known
    void* rm_fd(const char* path) {
        for (size_t idx = 0; idx < fd_map.size(); idx++) {
            if (fd_map[idx].path == std::string(path)) {
                void* ret = fd_map[idx].filp;
                fd_map[idx].filp = nullptr;
                fd_map[idx].path = "";
                return ret;
            }
        }
        LOG_WARN("file '%s' not found in fd_map (already deleted?)", path);
        return nullptr;
    }

    void* rm_fd(int fd) {
        if (fd < (int)fd_map.size()) {
            void* ret = fd_map[fd].filp;
            fd_map[fd].filp = nullptr;
            fd_map[fd].path = "";
            return ret;
        } else {
            LOG_WARN("fd %d larger than fd_map size (%zu)", fd, fd_map.size());
            return nullptr;
        }
    }


    void* get_fd(const char* path) {
        for (size_t idx = 0; idx < fd_map.size(); idx++) {
            if (fd_map[idx].filp && fd_map[idx].path == std::string(path)) {
                return fd_map[idx].filp;
            }
        }
        LOG_WARN("file '%s' not found in fd_map", path);
        return nullptr;
    }

    void* get_filp(int fd) {
        if (fd < (int)fd_map.size()) {
            return fd_map[fd].filp;
        } else {
            LOG_WARN("fd %d larger than fd_map size (%zu)", fd, fd_map.size());
            return nullptr;
        }

}
};
