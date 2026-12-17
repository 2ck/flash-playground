#define MALLOC_TRACKER_IMPLEMENTATION

#include "bench.hpp"
#include "flash.hpp"

int main(int argc, char **argv) {
    // get flash config
    std::string r_gr = std::getenv("FLASH_READ_GRANULARITY")
                           ? std::string(std::getenv("FLASH_READ_GRANULARITY"))
                           : "";
    std::string w_gr = std::getenv("FLASH_WRITE_GRANULARITY")
                           ? std::string(std::getenv("FLASH_WRITE_GRANULARITY"))
                           : "";
    Config flash_config{
        std::getenv("FLASH_SIZE") ? atoi(std::getenv("FLASH_SIZE")) : MiB(128),
        std::getenv("FLASH_PAGE_SIZE") ? atoi(std::getenv("FLASH_PAGE_SIZE"))
                                       : 256U,
        std::getenv("FLASH_SECTOR_SIZE")
            ? atoi(std::getenv("FLASH_SECTOR_SIZE"))
            : KiB(4),
        r_gr == "PAGE_WISE" ? Config::PAGE_WISE : Config::BYTE_WISE,
        w_gr == "PAGE_WISE" ? Config::PAGE_WISE : Config::BYTE_WISE,
    };

    VirtualNORFlash flash(flash_config);
    // VirtualECCNORFlash flash(flash_config);
    flash.print_config();

    const char *bench_file = argc > 1 ? argv[1] : "bench/default.yaml";

    BenchConfig config(bench_file);
    if (config.output_active("csv")) {
        // csv header, TODO: does this need to be dynamic?
        printf("fs,run,op,size,B_r,B_w,B_e,B_free\n");
    }

    for (const std::string fs : config.file_systems) {
        auto bench = make_bench(fs, &flash);
        bench->attach_config(config);
        BenchResult result = bench->execute();
        (void)result;
        bench->finish();
        delete bench;
    }

    return 0;
}
