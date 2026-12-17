# VFLASHSIM's Benchmark Description Language

VFLASHSIM can run very flexible benchmarks and measurements, which is why the benchmarks are described as YAML files instead of code.
A benchmark description defines a set of steps to be executed, along with parameters and outputs.

## Structure

The [default benchmark](default.yaml) looks like this:

```yaml
file_systems: [LFS, SPIFFS, YAFFS]

variables:
  file_sizes: [4K, 16K, 128K]
  ops: [read, write, compress]

outputs: [csv, trace, flame, allocs]

runs:
  - name: default

    steps:
      - foreach:
          variable: op
          values: "${ops}"
          steps:
            - foreach:
                variable: file_size
                values: "${file_sizes}"
                steps:
                  - chip_erase
                  - mount

                  - measure:
                      - invoke:
                          op: "${op}"
                          size: "${file_size}"

                  - unmount
```

This will execute a total of 27 benchmarks, for each combination of file size, operation (read/write/compress), and file system.
It will output csv-formatted flash operation counts for each run, along with call stacks for flame graph creation and measured memory allocations (malloc).

## Outputs

Multiple outputs can be requested simultaneously.

```yaml
outputs: [csv, trace, heatmap]
```

| Output     | Description                                                    |
|:-----------|:---------------------------------------------------------------|
| `csv`      | Comma-separated operation counts and sizes.                    |
| `trace`    | Operation traces. (see WARNING)                                |
| `flame`    | Call stacks for flame graph generation. (see NOTE and WARNING) |
| `allocs`   | Malloc statistics.                                             |
| `heatmap`  | Program/erase heatmap.                                         |
| `classify` | Fault injection outcome classification.                        |


> WARNING: Currently, the trace and csv outputs need to appear together, and no trace file is actually generated. Call stacks are overwritten each time so only the last run is saved. These are FIXMEs.

> NOTE: Unlike for conventional flame graphs, there is no time-based sampling, as VFLASHSIM does not simulate flash operation latency; instead one call stack is saved for every virtual flash operation. To approximate time-based flame graphs, the samples should be weighted according to the respective flash operation latencies (read/program/erase), as e.g. a single flash program has an order of magnitude higher latency than a flash read.

## Variables

Variables hold values, lists, or inclusive ranges, and are referenced later using `${name}`.
They can be specified globally, or within a run in a `foreach` step.
File sizes can be specified as raw numbers or with suffixes like `K` and `M` for KiB and MiB.

```yaml
variables:
  iterations: 16
  file_sizes: [4K, 16K, 128K]

# ...
foreach:
  variable: foobar
  values:
    range: [0, 7] # 0, 1, 2, 3, 4, 5, 6, 7
```

## Steps

Steps are executed sequentially.
Some steps represent control flow (foreach/repeat), others operations or measurements.

| Step               | Description                                                                              |
|:-------------------|:-----------------------------------------------------------------------------------------|
| `foreach`          | Execute child steps for each value of the loop `variable`.                               |
| `repeat`           | Repeat child steps `count` times.                                                        |
|                    |                                                                                          |
| `chip_erase`       | Erase the virtual flash.                                                                 |
| `load_fixture`     | Load the given initial file system state, either a fill percentage or a preset.          |
| `mount`            | Mount the file system.                                                                   |
| `unmount`          | Unmount the file system.                                                                 |
| `invoke`           | Execute a workload operation with the given parameters.                                  |
| `measure`          | Take measurements during the child steps.                                                |
|                    |                                                                                          |
| `flip_bit`         | Inject a fault at a specified bit location.                                              |
| `flip_random_bits` | Inject faults at random locations.                                                       |
| `verify`           | Verify file system contents: open every file and compare contents against a stored hash. |
|                    |                                                                                          |
