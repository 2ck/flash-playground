#pragma once

#include <cstdint>
#include <expected>
#include <random>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unordered_map>

#include "NF2FS/NF2FS_code/NF2FS_rw.h"

#include "xxhash.h"

#include "benchconfig.hpp"
#include "flash.hpp"
#include "fs.hpp"
#include "lfs.hpp"
#include "nf2fs.hpp"
#include "r2f2.hpp"
#include "spiffs.hpp"
#include "yaffs.hpp"

#include "r2f2_defines.h"

#include "util/logger.hpp"
#include "util/malloc_tracker.h"

static size_t str_to_size(const std::string &str) {
    size_t base_size = strtoull(str.c_str(), nullptr, 10);
    switch (str.back()) {
    case 'K':
        return base_size * 1024;
    case 'M':
        return base_size * 1024 * 1024;
    case 'G':
        return base_size * 1024 * 1024 * 1024;
    default:
        return base_size;
    }
}

static bool str_to_bool(const std::string &str) {
    if (str == "y" || str == "yes" || str == "1") {
        return true;
    } else {
        return false;
    }
}

struct bench_ret_t {
    enum class err_code {
        BENCH_ERR,
        FS_ERR,
        FS_ERR_CRASH,
        FS_ERR_TIMEOUT,
        FS_ERR_MOUNT,
        FS_ERR_UNMOUNT,
        FS_ERR_HASH,
        FS_ERR_OPEN,
        FS_ERR_SEEK,
        FS_ERR_READ,
        FS_ERR_WRITE,
        FS_ERR_CLOSE
    } code;
    std::string msg;
    std::vector<std::string> ctx;
    void dump() {
        const char *code_string =
            (code == err_code::BENCH_ERR)        ? "BENCH_ERR"
            : (code == err_code::FS_ERR)         ? "FS_ERR"
            : (code == err_code::FS_ERR_CRASH)   ? "FS_ERR_CRASH"
            : (code == err_code::FS_ERR_TIMEOUT) ? "FS_ERR_TIMEOUT"
            : (code == err_code::FS_ERR_MOUNT)   ? "FS_ERR_MOUNT"
            : (code == err_code::FS_ERR_UNMOUNT) ? "FS_ERR_UNMOUNT"
            : (code == err_code::FS_ERR_HASH)    ? "FS_ERR_HASH"
            : (code == err_code::FS_ERR_OPEN)    ? "FS_ERR_OPEN"
            : (code == err_code::FS_ERR_SEEK)    ? "FS_ERR_SEEK"
            : (code == err_code::FS_ERR_READ)    ? "FS_ERR_READ"
            : (code == err_code::FS_ERR_WRITE)   ? "FS_ERR_WRITE"
            : (code == err_code::FS_ERR_CLOSE)   ? "FS_ERR_CLOSE"
                                                 : "UNKNOWN_ERR";
        printf("# %s: '%s', ctx: {", code_string, msg.c_str());
        for (auto &entry : ctx) {
            printf("%s, ", entry.c_str());
        }
        printf("}\n");
    }
};
typedef std::expected<void, bench_ret_t> BenchResult;

class Generic_Bench {
  protected:
    BenchConfig *config = nullptr;
    std::string fs_name;

  public:
    virtual void attach_config(BenchConfig &config) {
        this->config = &config;
    }

    void set_fs_name(std::string name) {
        this->fs_name = name;
    }

    virtual BenchResult execute() = 0;

    virtual void finish() = 0;

    virtual ~Generic_Bench() = default;
};

template <typename FS> class Bench : public Generic_Bench {
  private:
    std::random_device rd;
    std::mt19937 gen;
    std::uniform_int_distribution<uint8_t> dis;
    std::uniform_int_distribution<uint32_t> dis32;

    bool output_active(const char *name) {
        return config->output_active(name);
    }

    std::string get_arg(const BenchConfig::Step &step, const char *name,
                        bool warn = true) {
        auto arg = step.args.find(name);

        if (arg == step.args.end()) {
            if (warn) {
                LOG_WARN("could not expand variable %s", name);
            }
            return "";
        }

        return config->expand(arg->second);
    }

    void prepare_fixture(const BenchConfig::Run &run) {
        VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);

        flash->phys_chip_erase();

        auto &fixture_variant = run.fixture;

        if (auto *fixture =
                std::get_if<BenchConfig::Fixture>(&fixture_variant)) {
            if (fixture->prefill.empty()) {
                LOG_WARN("run has fixture but prefill 0");
                return;
            }

            size_t fill_level = str_to_size(fixture->prefill);
            if (fill_level == 0) {
                return;
            }

            // Check if we have, and if yes load, a snapshot of the flash with
            // the given parameters, which saves some time.
            if (flash->load_snapshot(fs_name, fill_level, fixture->keep)) {
                return;
            }

            // We had no snapshot, so apply prefill and take one
            ASSERT_RESULT(fs.mount(), ==, 0);
            fill_fs(fill_level, fixture->keep);
            ASSERT_RESULT(fs.unmount(), ==, 0);

            flash->take_snapshot(fs_name, fill_level, fixture->keep);
        } else if (auto *fixture = std::get_if<BenchConfig::PresetFixture>(
                       &fixture_variant)) {
            // hack where we ignore the last two elements
            // TODO: improve snapshotting?
            std::string snapshot_name =
                fs_name + "_fixture_preset_" + fixture->preset_name;
            if (flash->load_snapshot(snapshot_name, 0, true)) {
                return;
            }
            prepare_fixture_preset(fixture);
            flash->take_snapshot(snapshot_name, 0, true);
        }
    }

    void prepare_fixture_preset(auto &fixture) {
        if (fixture->preset_name == "large_files") {
            fs.mount();
            write_file(0, dev->get_config().size / 4, true, "/large_file_1");
            ASSERT_RESULT(fs.mkdir("/subdir/", 0), ==, 0);
            write_file(0, dev->get_config().size / 4, true,
                       "/subdir/large_file_2");
            write_file(0, dev->get_config().size / 4, true,
                       "/subdir/large_file_3");
            fs.unmount();
        } else if (fixture->preset_name == "aged") {
            fs.mount();
            write_file(0, 8 * 1024, true, "/someconf.txt");
            size_t smallfile_size = 1024;
            write_file(0, smallfile_size, true, "/smallfile");

            for (size_t idx = 0; idx < 8; idx++) {
                std::string dir = "/sensor_" + std::to_string(idx);
                ASSERT_RESULT(fs.mkdir(dir.c_str(), 0), ==, 0);
            }
            size_t iterations = 50;
            size_t keep_last = 4;
            for (size_t iter = 0; iter < iterations; iter++) {
                for (size_t idx = 0; idx < 8; idx++) {
                    std::string dir = "/sensor_" + std::to_string(idx);
                    std::string file_name =
                        dir + "/log_" + std::to_string(iter);
                    write_file(0, dev->get_config().size / 64, true,
                               file_name.c_str());

                    if (iter >= keep_last) {
                        std::string remove_name =
                            dir + "/log_" + std::to_string(iter - keep_last);
                        ASSERT_RESULT(fs.remove(remove_name.c_str()), ==, 0);
                        fs_contents.map.erase(remove_name);
                    }
                }
                if (iter % 5 == 0) {
                    int fd = ASSERT_RESULT_RET(
                        fs.open("/smallfile", fs.oflags.sim_O_WRONLY), >=, 0);
                    ASSERT_RESULT(fs.lseek(fd, smallfile_size, 0), ==,
                                  smallfile_size);

                    std::vector<uint8_t> buffer(write_file_chunk_size);
                    for (size_t j = 0; j < write_file_chunk_size; j++) {
                        buffer[j] = gen_byte();
                    }
                    ASSERT_RESULT(
                        fs.write(fd, buffer.data(), write_file_chunk_size), ==,
                        write_file_chunk_size);
                    smallfile_size += write_file_chunk_size;
                    ASSERT_RESULT(fs.close(fd), ==, 0);
                }
            }

            fs_contents.map["/smallfile"] = {
                smallfile_size, get_hash("/smallfile", smallfile_size)};

            fs.unmount();
        } else {
            LOG_WARN("preset fixture %s unimplemented",
                     fixture->preset_name.c_str());
        }
    }

    struct {
        struct val {
            size_t size;
            XXH128_hash_t hash;
        };
        std::unordered_map<std::string, val> map;
    } fs_contents;

    XXH128_hash_t get_hash(const char *file, size_t size) {
        XXH128_hash_t hash;

        XXH3_state_t *const state = XXH3_createState();
        XXH3_128bits_reset(state);

        std::vector<uint8_t> buf(write_file_chunk_size);
        int fd = ASSERT_RESULT_RET(fs.open(file, read_file_flags), >=, 0);
        off_t pos = 0;
        while (pos < (off_t)size) {
            ASSERT_RESULT(fs.lseek(fd, pos, 0), ==, pos);
            size_t to_read = MIN(buf.size(), size - pos);
            assert(to_read > 0);
            ASSERT_RESULT(fs.read(fd, buf.data(), to_read), ==, to_read);
            XXH3_128bits_update(state, buf.data(), to_read);
            pos += to_read;
        }
        ASSERT_RESULT(fs.close(fd), ==, 0);

        hash = XXH3_128bits_digest(state);

        XXH3_freeState(state);

        return hash;
    }

    // TODO: check errors for all files? or keep it as !all_okay == fail
    BenchResult verify_fs() {
        BenchResult retval = {};

        // first try opening and closing all files
        for (auto &entry : fs_contents.map) {
            int fd = fs.open(entry.first.c_str(), read_file_flags);
            if (fd < 0) {
                return std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::FS_ERR_OPEN,
                     .msg = "open fail for file " + entry.first,
                     .ctx = {}});
            }
            int close_ret = fs.close(fd);
            if (close_ret != 0) {
                return std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::FS_ERR_CLOSE,
                     .msg = "close fail for file " + entry.first,
                     .ctx = {}});
            }
        }

        // then check the file content integrity via hash
        XXH128_hash_t got_hash;
        XXH3_state_t *const state = XXH3_createState();
        for (auto &entry : fs_contents.map) {
            // don't use get_hash here to be able to differentiate errors during
            // file access
            XXH3_128bits_reset(state);

            std::vector<uint8_t> buf(write_file_chunk_size);
            int fd = fs.open(entry.first.c_str(), read_file_flags);
            if (fd < 0) {
                retval = std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::FS_ERR_OPEN,
                     .msg = "open fail for file " + entry.first,
                     .ctx = {}});
                break;
            }
            off_t pos = 0;
            while (pos < (off_t)entry.second.size) {
                off_t seek_pos = fs.lseek(fd, pos, 0);
                if (seek_pos != pos) {
                    retval = std::unexpected<bench_ret_t>(
                        {.code = bench_ret_t::err_code::FS_ERR_SEEK,
                         .msg = "lseek fail for file " + entry.first,
                         .ctx = {}});
                    break;
                }
                size_t to_read = MIN(buf.size(), entry.second.size - pos);
                assert(to_read > 0);
                ssize_t read_ret = fs.read(fd, buf.data(), to_read);
                if (read_ret != (ssize_t)to_read) {
                    retval = std::unexpected<bench_ret_t>(
                        {.code = bench_ret_t::err_code::FS_ERR_READ,
                         .msg = "read fail for file " + entry.first,
                         .ctx = {}});
                    break;
                }

                XXH3_128bits_update(state, buf.data(), to_read);

                pos += to_read;
            }
            int close_ret = fs.close(fd);
            if (close_ret != 0) {
                retval = std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::FS_ERR_CLOSE,
                     .msg = "close fail for file " + entry.first,
                     .ctx = {}});
                break;
            }

            got_hash = XXH3_128bits_digest(state);

            if (XXH128_cmp(&got_hash, &entry.second.hash) != 0) {
                // LOG_ERR("hash mismatch for file '%s', got 0x%x%x, expecting
                // 0x%x%x",
                //         entry.first.c_str(),
                //         got_hash.high64, got_hash.low64,
                //         entry.second.hash.high64, entry.second.hash.low64
                //         );

                retval = std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::FS_ERR_HASH,
                     .msg = "hash mismatch for file " + entry.first,
                     .ctx = {}});
                break;
            }
        }
        XXH3_freeState(state);
        return retval;
    }

    struct {
        std::string name;
        std::string op;
    } run_ctx;

    BenchResult execute_run(const BenchConfig::Run &run,
                            std::vector<bench_ret_t> &bench_errs) {
        run_ctx = {""};
        run_ctx.name = run.name;
        for (const BenchConfig::Step &step : run.steps) {
            BenchResult result = execute_step(run, step, bench_errs);
            if (!result) {
                result.error().ctx.push_back("execute_run");
                bench_errs.push_back(result.error());
            }
        }
        return {};
    }

    // NOTE: steps are not necessarily top-level run.steps, but may be nested
    BenchResult execute_steps(const BenchConfig::Run &run,
                              const std::vector<BenchConfig::Step> &steps,
                              std::vector<bench_ret_t> &bench_errs) {
        for (const BenchConfig::Step &step : steps) {
            BenchResult result = execute_step(run, step, bench_errs);
            if (!result) {
                result.error().ctx.push_back("execute_steps");
                return result;
            }
        }
        return {};
    }

    BenchResult execute_step(const BenchConfig::Run &run,
                             const BenchConfig::Step &step,
                             std::vector<bench_ret_t> &bench_errs) {
        if (step.type == BenchConfig::ACTION) {
            BenchResult result = execute_action(run, step, bench_errs);
            if (yaffs_abort_bug) {
                if (!result) {
                    result.error().ctx.push_back("yaffs bug");
                } else {
                    if (step.action == "mount") {
                        result = std::unexpected(bench_ret_t{
                            .code = bench_ret_t::err_code::FS_ERR_MOUNT,
                            .msg = "yaffs bug during mount",
                            .ctx = {}});
                    } else {
                        result = std::unexpected(bench_ret_t{
                            .code = bench_ret_t::err_code::FS_ERR,
                            .msg = "yaffs bug during action " + step.action,
                            .ctx = {}});
                    }
                }
                yaffs_abort_bug = 0;
            }
            if (!result) {
                result.error().ctx.push_back("execute_action " + step.action);
                return result;
            }
        } else if (step.type == BenchConfig::REPEAT) {
            size_t count = str_to_size(step.repeat_count);
            LOG_INFO("repeat count %zu", count);

            for (size_t i = 0; i < count; i++) {
                BenchResult result =
                    execute_steps(run, step.children, bench_errs);
                if (!result) {
                    result.error().ctx.push_back("repeat i=" +
                                                 std::to_string(i));
                    if (output_active("classify")) {
                        result.error().dump();
                    }
                    // return result;
                    reset_fs();
                }
            }
        } else if (step.type == BenchConfig::FOREACH) {
            std::vector<std::string> values;

            for (const std::string &value : step.foreach_values) {
                std::vector<std::string> items =
                    config->split_list(config->expand(value));
                values.insert(values.end(), items.begin(), items.end());
            }

            for (const std::string &value : values) {
                config->variables[step.foreach_variable] = value;
                if (step.foreach_variable == "op" ||
                    step.foreach_variable == "flip_count") {
                    LOG_INFO("%s = %s", step.foreach_variable.c_str(),
                             value.c_str());
                }

                pid_t pid = fork();

                // child: run steps
                if (pid == 0) {
                    BenchResult result =
                        execute_steps(run, step.children, bench_errs);
                    if (!result) {
                        result.error().ctx.push_back("foreach val=" + value);
                        // bench_errs.push_back(result.error());
                        if (output_active("classify")) {
                            result.error().dump();
                        }
                        reset_fs();
                        fflush(NULL);
                        _exit((int)result.error().code);
                    }
                    fflush(NULL);
                    _exit(0);
                }

                // parent: handle outcome
                int status;

                bool timeout = false;
                int timeout_seconds = 0;
                if (timeout_seconds <= 0) {
                    waitpid(pid, &status, 0);
                } else {
                    auto start = std::chrono::steady_clock::now();

                    while (true) {
                        pid_t ret = waitpid(pid, &status, WNOHANG);

                        if (ret == pid) {
                            break;
                        }

                        if (std::chrono::steady_clock::now() - start >
                            std::chrono::seconds(10)) {
                            kill(pid, SIGKILL);
                            waitpid(pid, &status, 0);
                            timeout = true;
                            break;
                        }

                        usleep(10000);
                    }
                }

                if (WIFEXITED(status)) {
                    int code = WEXITSTATUS(status);

                    if (code == 0) {
                        // success
                    } else {
                        // get the error from the return value
                        auto err = static_cast<bench_ret_t::err_code>(code);
                        // we don't actually do anything with it, but we can get
                        // the retval like this
                    }
                }
                if (timeout) {
                    // this has to come before the SIG check, because we kill on
                    // timeout
                    bench_ret_t err = {
                        .code = bench_ret_t::err_code::FS_ERR_TIMEOUT,
                        .msg = "benchmark timed out",
                        .ctx = {"foreach val=" + value}};

                    if (output_active("classify")) {
                        err.dump();
                    }
                } else if (WIFSIGNALED(status)) {
                    int sig = WTERMSIG(status);

                    bench_ret_t err = {.code =
                                           bench_ret_t::err_code::FS_ERR_CRASH,
                                       .msg = "process terminated by signal " +
                                              std::to_string(sig),
                                       .ctx = {"foreach val=" + value}};

                    if (output_active("classify")) {
                        err.dump();
                    }

                    reset_fs();
                }
            }
        } else if (step.type == BenchConfig::MEASURE) {
            LOG_DEBUG("start measure");
            VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);

            if (flash && output_active("trace")) {
                flash->trace.enable();
            }

            if (output_active("flame")) {
                flame_sampler::enable_sampling();
            }

            if (fs_name == "R2F2") {
                reset_bch_counts();
            }

            BenchResult result = execute_steps(run, step.children, bench_errs);

            if (output_active("flame")) {
                flame_sampler::disable_sampling();
            }

            if (flash && output_active("trace")) {
                flash->trace.disable();
            }

            LOG_DEBUG("end measure");

            if (output_active("csv")) {
                print_csv();

                if (flash && output_active("heatmap")) {
                    flash->trace.print_heatmap();
                }
                flash->trace.reset();
            }

            if (!result) {
                result.error().ctx.push_back("measure step");
            }
            return result;
        } else {
            LOG_ERR("unhandled step type");
            return std::unexpected(
                bench_ret_t{.code = bench_ret_t::err_code::BENCH_ERR,
                            .msg = "unexpected step type",
                            .ctx = {}});
        }
        return {};
    }

    BenchResult execute_action(const BenchConfig::Run &run,
                               const BenchConfig::Step &step,
                               std::vector<bench_ret_t> &bench_errs) {
        run_ctx.op = step.action;
        if (step.action == "chip_erase") {
            LOG_DEBUG("action: chip_erase");
            VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
            if (flash && !config->dry_run) {
                flash->phys_chip_erase();
            }
        } else if (step.action == "load_fixture") {
            LOG_DEBUG("load run fixture");
            prepare_fixture(run);
        } else if (step.action == "verify") {
            return verify_fs();
        } else if (step.action == "mount") {
            LOG_DEBUG("action: mount");
            if (!config->dry_run) {
                int ret = fs.mount();
                if (ret != 0) {
                    return std::unexpected<bench_ret_t>(
                        {.code = bench_ret_t::err_code::FS_ERR_MOUNT,
                         .msg = "mount failed: " + std::to_string(ret),
                         .ctx = {}});
                }
            }
        } else if (step.action == "unmount") {
            LOG_DEBUG("action: unmount");
            if (!config->dry_run) {
                int ret = fs.unmount();
                if (ret != 0) {
                    return std::unexpected<bench_ret_t>(
                        {.code = bench_ret_t::err_code::FS_ERR_UNMOUNT,
                         .msg = "unmount failed: " + std::to_string(ret),
                         .ctx = {}});
                }
            }
        } else if (step.action == "invoke") {
            std::string op = get_arg(step, "op");
            run_ctx.op = op;
            std::string size = get_arg(step, "size", false);
            std::string keep = get_arg(step, "keep", false);
            if (keep == "") {
                keep = "y";
            }
            std::string file_name = get_arg(step, "name", false);
            if (file_name == "") {
                file_name = "/file";
            }

            if (size.empty() && op != "open") {
                LOG_ERR("no size given for op '%s'", op.c_str());
                return std::unexpected<bench_ret_t>(
                    {.code = bench_ret_t::err_code::BENCH_ERR,
                     .msg = "no size for op " + op,
                     .ctx = {}});
            }

            LOG_DEBUG("action: '%s' (size '%s', keep '%s', name '%s')",
                      op.c_str(), size.c_str(), keep.c_str(),
                      file_name.c_str());
            if (!config->dry_run) {
                BenchResult result =
                    dispatch(op, str_to_size(size), str_to_bool(keep),
                             file_name.c_str());
                if (!result) {
                    result.error().ctx.push_back("invoke " + op);
                }
                return result;
            }
        } else if (step.action == "flip_bit") {
            size_t location = str_to_size(get_arg(step, "location"));
            size_t burst_length = str_to_size(get_arg(step, "burst_length"));
            VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
            if (flash) {
                flash->flip_bit(location, burst_length);
            } else {
                LOG_ERR("can't flip bit in this Device");
            }
        } else if (step.action == "flip_random_bits") {
            size_t count = str_to_size(get_arg(step, "count"));
            size_t burst_length = str_to_size(get_arg(step, "burst_length"));
            for (size_t i = 0; i < count; i++) {
                uint32_t loc = gen_4_bytes() % dev->get_config().size * 8;
                VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
                if (flash) {
                    flash->flip_bit(loc, burst_length);
                } else {
                    LOG_ERR("can't flip bit in this Device");
                }
            }
        } else {
            LOG_ERR("unhandled action '%s'", step.action.c_str());
            return std::unexpected<bench_ret_t>(
                {.code = bench_ret_t::err_code::BENCH_ERR,
                 .msg = "unhandled action " + step.action,
                 .ctx = {}});
        }
        return {};
    }

  protected:
    Device *dev;
    FS fs;

    void reset_fs() {
        // May fail after FI, but e.g. LFS will leak memory if we don't try.
        fs.unmount();
        std::destroy_at(&fs);
        std::construct_at(&fs, dev);
    }

    int write_file_flags;
    int read_file_flags;
    size_t write_file_chunk_size;

    size_t max_file_size = MiB(64);

    uint8_t rnd_byte = 0x42;
    uint8_t gen_byte() {
        return rnd_byte++ % 256;
        // return 0x42;
        // return dis(gen);
    }
    uint32_t gen_4_bytes() {
        return dis32(gen);
    }

    bool trace_disable() {
        VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
        if (!flash) {
            return false;
        }
        return flash->trace.disable();
    }

    void trace_restore(bool state) {
        VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
        if (!flash) {
            return;
        }
        flash->trace.restore(state);
    }

  public:
    Bench(Device *dev)
        : gen(rd()), dis(0, UINT8_MAX), dis32(0, UINT32_MAX), dev(dev),
          fs(dev) {
        write_file_flags = fs.oflags.sim_O_WRONLY | fs.oflags.sim_O_CREAT |
                           fs.oflags.sim_O_EXCL;
        read_file_flags = fs.oflags.sim_O_RDONLY;
    }

    BenchResult execute() override {
        for (const BenchConfig::Run &run : config->runs) {
            // prepare fixture (at least chip-erase) once before each set of
            // runs so the first iteration doesn't take much longer than the
            // others
            prepare_fixture(run);

            std::vector<bench_ret_t> bench_errs;

            BenchResult result = execute_run(run, bench_errs);
            if (!result) {
                result.error().ctx.push_back("execute");
                return result;
            }

            // if (output_active("classify")) {
            //     for (auto& err : bench_errs) {
            //         err.dump();
            //     }
            // }
        }
        return {};
    }

    void finish() override {
        if (output_active("flame")) {
            flame_sampler::dump("stacks.folded");
        }

        VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);

        // if (flash && output_active("trace")) {
        //     flash->trace.summary();
        // }

        // if (flash && output_active("heatmap")) {
        //     flash->trace.print_heatmap();
        // }

        if (output_active("allocs")) {
            LOG_INFO("memory (after mount): current: %zu  peak: %zu",
                     mt_current_bytes(), mt_peak_bytes());
        }
    }

    virtual void drop_cache() = 0;

    void set_write_chunk_size(const size_t s) {
        write_file_chunk_size = s;
    }

    void print_csv() {
        VirtualNORFlash *flash = dynamic_cast<VirtualNORFlash *>(dev);
        if (!flash) {
            return;
        }

        printf("%s%s, %s, %s, ", fs_name.c_str(),
               flash->get_config().page_size != 256 ? "_RS" : "",
               run_ctx.name.c_str(), run_ctx.op.c_str());

        printf("%zu, ", str_to_size(config->variables["file_size"]));
        flash->trace.print_rwe();
        size_t free_pages = flash->count_free_pages();
        printf(", %zu\n", free_pages * flash->get_config().page_size);
        if (fs_name == "R2F2") {
            print_bch_counts();
        } else {
            if (flash->get_config().page_size != 256) {
                printf("# RS: data_page en=%zu de=%zu\n",
                       flash->trace.write_pg(), flash->trace.read_pg());
            }
        }
    }

    BenchResult dispatch(std::string op, size_t size, bool keep,
                         const char *name) {
        BenchResult result = {};
        if (op == "write") {
            write_file(0, size, keep, name);
        } else if (op == "write_parallel") {
            write_files_parallel(0, size / 4, 4);
        } else if (op == "read") {
            read_file(size);
        } else if (op == "compress") {
            compress_file(size);
        } else if (op == "open") {
            return open_close(name);
        } else if (op == "open_close") {
            open_close_files(size);
        } else if (op == "test") {
            fs_test();
        } else {
            LOG_ERR("unimplemented benchmark option %s", op.c_str());
            return std::unexpected(
                bench_ret_t{.code = bench_ret_t::err_code::BENCH_ERR,
                            .msg = op + "unimplemented",
                            .ctx = {}});
        }
        return result;
    }

    void fs_test() {
        int fd;
        // close and re-open file
        std::string file_name = "/testfile";
        fd = ASSERT_RESULT_RET(
            fs.open(file_name.c_str(), fs.oflags.sim_O_CREAT), >=, 0);
        ASSERT_RESULT(fs.close(fd), ==, 0);
        fd = ASSERT_RESULT_RET(fs.open(file_name.c_str(), 0), >=, 0);
        ASSERT_RESULT(fs.close(fd), ==, 0);

        // write and read back
        file_name = "/something";
        fd = ASSERT_RESULT_RET(
            fs.open(file_name.c_str(),
                    fs.oflags.sim_O_CREAT | fs.oflags.sim_O_RDWR),
            >=, 0);
        const char *data = "This contains some text just for testing and stuff";
        size_t datalen = strlen(data) + 1;
        ASSERT_RESULT(fs.write(fd, data, datalen), ==, (ssize_t)datalen);
        ASSERT_RESULT(fs.fsync(fd), ==, 0);
        std::vector<uint8_t> buf(strlen(data) + 1);
        ASSERT_RESULT(fs.lseek(fd, 0, 0), ==, 0);
        ASSERT_RESULT(fs.read(fd, buf.data(), buf.size()), ==,
                      (ssize_t)buf.size());
        ASSERT_RESULT(memcmp(data, buf.data(), buf.size()), ==, 0);
        ASSERT_RESULT(fs.close(fd), ==, 0);

        // write a lot, then read back a particular bit
        file_name = "/anotherthing";
        fd = ASSERT_RESULT_RET(
            fs.open(file_name.c_str(),
                    fs.oflags.sim_O_CREAT | fs.oflags.sim_O_RDWR),
            >=, 0);
        std::vector<uint8_t> randombuf(write_file_chunk_size);
        off_t pos = 0;
        for (int i = 0; i < 8; i++) {
            memset(randombuf.data(), gen_byte(), randombuf.size());
            ASSERT_RESULT(fs.lseek(fd, pos, 0), ==, pos);
            ASSERT_RESULT(fs.write(fd, randombuf.data(), randombuf.size()), ==,
                          (ssize_t)randombuf.size());
            pos += randombuf.size();
        }
        ASSERT_RESULT(fs.write(fd, data, datalen), ==, (ssize_t)datalen);
        pos += datalen;
        for (int i = 0; i < 8; i++) {
            memset(randombuf.data(), gen_byte(), randombuf.size());
            ASSERT_RESULT(fs.lseek(fd, pos, 0), ==, pos);
            ASSERT_RESULT(fs.write(fd, randombuf.data(), randombuf.size()), ==,
                          (ssize_t)randombuf.size());
            pos += randombuf.size();
        }
        ASSERT_RESULT(fs.fsync(fd), ==, 0);

        ASSERT_RESULT(fs.lseek(fd, 8 * randombuf.size(), 0), ==,
                      8 * randombuf.size());
        std::vector<uint8_t> pagebuf(256);
        ASSERT_RESULT(fs.read(fd, pagebuf.data(), pagebuf.size()), ==,
                      (ssize_t)pagebuf.size());

        for (size_t i = 0; i < 16; i++) {
            ASSERT_RESULT(fs.lseek(fd, i * pagebuf.size(), 0), ==,
                          i * pagebuf.size());
            ASSERT_RESULT(fs.read(fd, pagebuf.data(), pagebuf.size()), ==,
                          (ssize_t)pagebuf.size());
        }
        ASSERT_RESULT(fs.lseek(fd, 16 * pagebuf.size(), 0), ==,
                      16 * pagebuf.size());
        ASSERT_RESULT(fs.read(fd, pagebuf.data(), 51), ==, (ssize_t)51);

        ASSERT_RESULT(fs.close(fd), ==, 0);
        return;
    }

    virtual void fill_fs(const size_t percent, bool keep_files = true) {
        if (!percent) {
            return;
        }
        if (!(percent >= 1 && percent < 100)) {
            LOG_ERR("Invalid fill percentage %zu", percent);
        }

        // Fill level as in number of flash bytes that are not 0xFF
        // Approximation for the start, flash is pretty much empty (except for
        // mount metadata)
        size_t fill_level = 0;

        // Taking into account that metadata takes up space, write first file
        // that would get us halfway to the desired fill level
        size_t target_file_size = dev->get_config().size * percent / 100 / 2;
        target_file_size = std::min(target_file_size, max_file_size);

        size_t file_idx = 0;

        while (fill_level * 100 / dev->get_config().size < percent) {
            std::string file_name =
                "/filler_file_" + std::to_string(file_idx++);

            write_file(0, target_file_size, true, file_name.c_str());
            LOG_DEBUG("wrote file '%s' with size %zu B", file_name.c_str(),
                      target_file_size);

            size_t free_pages = dev->count_free_pages();
            fill_level = (dev->get_config().size -
                          free_pages * dev->get_config().page_size);
            LOG_DEBUG("current fill level: %zu B (%.3f percent), aka. %zu "
                      "pages / %zu B free",
                      fill_level, fill_level * 100.0 / dev->get_config().size,
                      free_pages, free_pages * dev->get_config().page_size);
            // Next file is half as big as the remaining space to be filled
            target_file_size =
                (dev->get_config().size * percent / 100 - fill_level) / 2;
            target_file_size = std::min(target_file_size, max_file_size);
            // We don't need 100% accuracy, so abort if the files we're writing
            // get too small
            if (!target_file_size ||
                target_file_size < dev->get_config().page_size) {
                break;
            }
        }

        if (!keep_files) {
            // reverse order for NF2FS
            // int because (size_t)0-- is > 0
            for (int i = file_idx - 1; i >= 0; i--) {
                std::string file_name = "/filler_file_" + std::to_string(i);
                ASSERT_RESULT(fs.remove(file_name.c_str()), >=, 0);
            }

            size_t free_pages = dev->count_free_pages();
            fill_level = (dev->get_config().size -
                          free_pages * dev->get_config().page_size);
        }

        LOG_INFO("# Final fill level: %.3f percent, target was %zu",
                 fill_level * 100.0 / dev->get_config().size, percent);

        fs.sync();
    }

    virtual void read_file(const size_t file_size, const char *name = "/file") {
        bool trace_state = trace_disable();
        bool flame_state = flame_sampler::sampling_enabled();
        if (flame_state) {
            flame_sampler::disable_sampling();
        }
        write_file(0, file_size, true, name);
        drop_cache();
        if (fs_name == "R2F2") {
            reset_bch_counts();
        }
        trace_restore(trace_state);
        if (flame_state) {
            flame_sampler::enable_sampling();
        }

        size_t read_chunk_size = write_file_chunk_size;

        int fd = ASSERT_RESULT_RET(fs.open(name, read_file_flags), >=, 0);

        std::vector<uint8_t> buf(read_chunk_size);

#if 1
        for (off_t pos = 0; pos < (off_t)file_size; pos += read_chunk_size) {
// #define RANDOM_READ
#  ifdef RANDOM_READ
            // random read
            size_t chunks = (file_size + read_chunk_size - 1) / read_chunk_size;
            off_t chunk_offset = gen_4_bytes() % chunks;
            off_t byte_offset = chunk_offset * read_chunk_size;
#  else
            // nevermind, sequential:
            off_t byte_offset = pos;
#  endif

            ASSERT_RESULT(fs.lseek(fd, byte_offset, 0), ==, byte_offset);
            ASSERT_RESULT(fs.read(fd, buf.data(), read_chunk_size), ==,
                          (ssize_t)read_chunk_size);
        }
#else
        for (off_t pos = 0; pos < (off_t)file_size; pos += read_chunk_size) {
            // seek forward two, then back one, and so on
            //         pos 0 1 2 3 4 5 6 7
            // seek_pos 1 2 3 0 5 6 7 4
            off_t seek_pos = ((pos / read_chunk_size) + 1) % 4 == 0
                                 ? pos - 3 * read_chunk_size
                                 : pos + read_chunk_size;
            // handle end case
            if (seek_pos >= file_size) {
                seek_pos -= 3 * read_chunk_size;
            }

            ASSERT_RESULT(fs.lseek(fd, seek_pos, 0), ==, seek_pos);
            ASSERT_RESULT(fs.read(fd, buf.data(), read_chunk_size), ==,
                          (ssize_t)read_chunk_size);
        }
#endif

        ASSERT_RESULT(fs.close(fd), ==, 0);
    }

    // variant 0 : sequential write from the start
    // variant 1 : sequential write from the back
    // variant 2 : random write
    virtual void write_file(const size_t variant, const size_t file_size,
                            bool keep, const char *name = "/file") {
        int fd = ASSERT_RESULT_RET(fs.open(name, write_file_flags), >=, 0);

        size_t chunk_size = write_file_chunk_size;
        size_t chunks = (file_size + chunk_size - 1) / chunk_size;

        std::vector<uint8_t> buffer(chunk_size);
        for (size_t i = 0; i < chunks; i++) {
            // Position in file for writing
            off_t chunk_offset = (variant == 0)   ? i
                                 : (variant == 1) ? (chunks - 1 - i)
                                                  : gen_4_bytes() % chunks;
            off_t byte_offset = chunk_offset * chunk_size;

            // Fill buffer with random data
            for (size_t j = 0; j < chunk_size; j++) {
                buffer[j] = gen_byte();
            }

            ASSERT_RESULT(fs.lseek(fd, byte_offset, 0), ==, byte_offset);

            ASSERT_RESULT(fs.write(fd, buffer.data(), chunk_size), ==,
                          (ssize_t)chunk_size);
        }

        ASSERT_RESULT(fs.fsync(fd), ==, 0);

        ASSERT_RESULT(fs.close(fd), ==, 0);
        if (!keep) {
            ASSERT_RESULT(fs.remove(name), ==, 0);
            fs_contents.map.erase(name);
        } else {
            fs_contents.map[name] = {file_size, get_hash(name, file_size)};
        }
    }

    virtual void write_files(const size_t variant, const size_t file_size,
                             const size_t count) {
        for (size_t i = 0; i < count; i++) {
            std::string file_name = std::string("/file") + std::to_string(i);
            write_file(variant, file_size, file_name.c_str());
        }
    }

    virtual void write_files_parallel(const size_t variant,
                                      const size_t file_size,
                                      const size_t file_count) {
        std::vector<int> fds(file_count, -1);

        size_t chunk_size = write_file_chunk_size;
        size_t chunks = (file_size + chunk_size - 1) / chunk_size;

        for (size_t ci = 0; ci < chunks; ci++) {
            for (size_t fi = 0; fi < file_count; fi++) {
                std::string file_name =
                    std::string("/file") + std::to_string(fi);

                if (fds[fi] < 0) {
                    fds[fi] = ASSERT_RESULT_RET(
                        fs.open(file_name.c_str(), write_file_flags), >=, 0);
                }

                std::vector<uint8_t> buffer(chunk_size);
                // Position in file for writing
                off_t chunk_offset = (variant == 0)   ? ci
                                     : (variant == 1) ? (chunks - 1 - ci)
                                                      : gen_4_bytes() % chunks;
                off_t byte_offset = chunk_offset * chunk_size;

                // Fill buffer with random data
                for (size_t j = 0; j < chunk_size; j++) {
                    buffer[j] = gen_byte();
                }

                ASSERT_RESULT(fs.lseek(fds[fi], byte_offset, 0), ==,
                              byte_offset);

                ASSERT_RESULT(fs.write(fds[fi], buffer.data(), chunk_size), ==,
                              (ssize_t)chunk_size);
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
        bool trace_state = trace_disable();
        std::string read_file_name = "/file";
        std::string write_file_name = "/file_compr";
        write_file(0, file_size, read_file_name.c_str());
        drop_cache();
        trace_restore(trace_state);

        size_t read_chunk_size = write_file_chunk_size;
        size_t write_chunk_size = read_chunk_size / 2;

        int read_fd = ASSERT_RESULT_RET(
            fs.open(read_file_name.c_str(), read_file_flags), >=, 0);
        int write_fd = ASSERT_RESULT_RET(
            fs.open(write_file_name.c_str(), write_file_flags), >=, 0);

        for (size_t pos = 0; pos < file_size; pos += read_chunk_size) {
            std::vector<uint8_t> buf(read_chunk_size);
            ASSERT_RESULT(fs.lseek(read_fd, pos, 0), ==, (off_t)pos);

            ASSERT_RESULT(fs.read(read_fd, buf.data(), read_chunk_size), ==,
                          (ssize_t)read_chunk_size);

            int byte_offset = pos / read_chunk_size * write_chunk_size;
            ASSERT_RESULT(fs.lseek(write_fd, byte_offset, 0), ==, byte_offset);

            ASSERT_RESULT(fs.write(write_fd, buf.data(), write_chunk_size), ==,
                          (ssize_t)write_chunk_size);
        }

        // For NF2FS: reverse order (FILO) file close
        ASSERT_RESULT(fs.fsync(write_fd), ==, 0);
        ASSERT_RESULT(fs.close(write_fd), ==, 0);

        ASSERT_RESULT(fs.close(read_fd), ==, 0);
    }

    virtual BenchResult open_close(const char *file_name = "/file") {
        int fd = fs.open(file_name, read_file_flags);
        if (fd < 0) {
            return std::unexpected<bench_ret_t>(
                {.code = bench_ret_t::err_code::FS_ERR_OPEN,
                 .msg = "open file " + std::string(file_name) +
                        " failed: " + std::to_string(fd),
                 .ctx = {}});
        }
        int ret = fs.close(fd);
        if (ret != 0) {
            return std::unexpected<bench_ret_t>(
                {.code = bench_ret_t::err_code::FS_ERR_CLOSE,
                 .msg = "close file " + std::string(file_name) +
                        " failed: " + std::to_string(ret),
                 .ctx = {}});
        }
        return {};
    }

    virtual void open_close_files(const size_t count) {
        for (size_t i = 0; i < count; i++) {
            std::string file_name = "/file" + std::to_string(i);
            int fd = ASSERT_RESULT_RET(
                fs.open(file_name.c_str(), write_file_flags), >=, 0);
            ASSERT_RESULT(fs.close(fd), ==, 0);
        }
    }
};

class SPIFFSBench : public Bench<SPIFFS> {
  public:
    SPIFFSBench(Device *dev) : Bench(dev) {
        write_file_chunk_size = fs.cfg.log_page_size;
    }

    void drop_cache() {
        spiffs_cache_init(&fs.fs);
    }
};

class LFSBench : public Bench<LittleFS> {
  public:
    LFSBench(Device *dev) : Bench(dev) {
        write_file_chunk_size = fs.lfs.cfg->prog_size;
    }

    void ls_files(const char *path = "/") {
        LOG_INFO("### listing files in directory '%s'", path);
        lfs_dir_t dir;
        lfs_dir_open(&fs.lfs, &dir, path);
        lfs_info dirinfo;
        while (lfs_dir_read(&fs.lfs, &dir, &dirinfo) != 0) {
            LOG_INFO("dir_read: got name '%s' size %u (type %u)", dirinfo.name,
                     dirinfo.size, dirinfo.type);
        }
        lfs_dir_close(&fs.lfs, &dir);
    }

    // copy pasted from inline functions in lfs.c
    void drop_cache() {
#define LFS_BLOCK_NULL ((lfs_block_t) - 1)
        fs.lfs.rcache.block = LFS_BLOCK_NULL;
        memset(fs.lfs.pcache.buffer, 0xff, fs.lfs.cfg->cache_size);
        fs.lfs.pcache.block = LFS_BLOCK_NULL;
    }
};

class NF2FSBench : public Bench<my_NF2FS> {
  public:
    NF2FSBench(Device *dev) : Bench(dev) {
        write_file_chunk_size = fs.NF2FS_cfg.prog_size;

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
    YAFFSBench(Device *dev) : Bench(dev) {
        write_file_chunk_size = fs.param->total_bytes_per_chunk;
    }

    // de-init to free allocated cache memory, before init (re)allocates
    void drop_cache() {
        yaffs_cache_deinit(&fs.yaffsdev);
        yaffs_cache_init(&fs.yaffsdev);
    }
};

class R2F2Bench : public Bench<R2F2> {
  public:
    R2F2Bench(Device *dev) : Bench(dev) {
        write_file_chunk_size = fs.cfg.geom.page_size;
    }

    void drop_cache() {
        // nop for now
    }
};

inline Generic_Bench *make_bench(const std::string fs_name, Device *flash) {
    Generic_Bench *bench;
    if (fs_name == "SPIFFS") {
        bench = new SPIFFSBench(flash);
    } else if (fs_name == "NF2FS") {
        bench = new NF2FSBench(flash);
    } else if (fs_name == "YAFFS") {
        bench = new YAFFSBench(flash);
    } else if (fs_name == "R2F2") {
        bench = new R2F2Bench(flash);
    } else {
        if (fs_name != "LFS") {
            LOG_WARN("Unknown fs_name '%s', using 'LFS' instead",
                     fs_name.c_str());
        }
        bench = new LFSBench(flash);
    }
    assert(bench != nullptr);
    bench->set_fs_name(fs_name);
    return bench;
}
