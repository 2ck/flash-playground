# VFLASHSIM / Flash Playground

This is a simulator for evaluating the performance of embedded flash file systems.
It models the interface to SPI NOR flash (see [`flash.hpp`](flash.hpp)), with a DRAM region as the flash storage and read/write/erase functions for guarded access to the memory.
At this interface, the simulator collects statistics about read/write/erase operations and their sizes.
Together with timing information from flash chip datasheets, the latency for workloads can be estimated from the operation statistics.
Currently, streaming read and write as well as compression are available as workloads (see [`bench.hpp`](bench.hpp)).
Benchmark runs are described in yaml files, see [`bench/README.md`](bench/README.md) for an in-depth description.
The available flash file systems are:

- [LittleFS](https://github.com/littlefs-project/littlefs)
- [SPIFFS](https://github.com/pellepl/spiffs)
- [NF2FS](https://github.com/HIT-HSSL/NF2FS)
- [YAFFS2](https://github.com/Aleph-One-Ltd/yaffs2)
- [R2F2](https://github.com/2ck/r2f2)

## Requirements

Benchmark parsing requires `yaml-cpp`.
For stack trace generation, `cpptrace` is required (and with it `libdwarf`).
Both are included in the devshell [`flake.nix`](flake.nix) and the [`Dockerfile`](Dockerfile).

### Flame Graphs

After running a benchmark with the `flame` output active, and the simulator compiled with `TRACE_OPS=1` (see [`flame_sampler.hpp`](util/flame_sampler.hpp)), the corresponding flame graph can be created as follows:

``` sh
flamegraph.pl stacks.folded > flamegraph.svg
```

This requires [Brendan Gregg's flame graph scripts](https://github.com/brendangregg/FlameGraph), which are also included in the devshell flake.nix.

## Quick start

Clone with submodules:

``` sh
git clone --recursive git@github.com:2ck/flash-playground.git --branch fast27-ae
```

Set up YAFFS (one time step):

``` sh
pushd .
cd yaffs2
git apply ../yaffs_smaller_header.patch
cd direct
./handle_common.sh copy
popd
```

Build and run:

``` sh
make run # *or*
make docker-run
```

## Reproducibility (FAST'27)

The [`data`](data) folder contains a [description](data/README.md) of how to perform the experiments from the FAST'27 paper on R2F2, as well as scripts to re-create the figures from the paper.
For convenience, measurement data is also provided.

## Configuration

While most parameters are set in the benchmark yaml, several can be overridden at runtime via environment variables, most importantly the file systems to be tested, and the flash geometry.
An adapted run may look like this:

``` sh
FILE_SYSTEMS=LFS,YAFFS FLASH_SIZE=16777216 make run ARGS=bench/mount.yaml
```

This will run the mount benchmark for LittleFS and YAFFS each, flash size of 16MiB.

The following table lists all supported environment variables:


| group          | variable                  | default                   | description                                                       |
|:---------------|:--------------------------|:--------------------------|-------------------------------------------------------------------|
| **benchmarks** | `FILE_SYSTEMS`            | value from yaml, or `LFS` | comma-separated list of "LFS", "SPIFFS", "NF2FS", "YAFFS", "R2F2" |
| **flash**      | `FLASH_SIZE`              | `MiB(128)`                | total flash size in bytes                                         |
|                | `FLASH_PAGE_SIZE`         | `256`                     | size of largest write unit                                        |
|                | `FLASH_SECTOR_SIZE`       | `KiB(4)`                  | size of flash erase unit                                          |
|                | `FLASH_READ_GRANULARITY`  | `BYTE_WISE`               | whether chunks < page\_size can be read                           |
|                | `FLASH_WRITE_GRANULARITY` | `BYTE_WISE`               | whether chunks < page\_size can be written                        |


## Associated Publications

"Simulation-Based Performance Characterization of Common NOR Flash File Systems" at SenSys'26.

"R2F2 – A Fault-Tolerant File System for NOR Flash in Space" at FAST'27.
