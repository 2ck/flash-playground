# Overview

This folder contains python scripts for (re-)creating the figures from the FAST'27 paper, along with sample data (except for Figure 6 due to the data size).
Running the respective script without any arguments produces the figure from the sample data (in `sample-data`).
More detailed instructions for each measurement are below.

## Requirements

The python scripts require matplotlib, numpy, and pandas.
The environment can be setup as follows:

``` sh
python3 -m venv .venv
source .venv/bin/activate
python3 -m pip install -r requirements.txt
```

## Possible frustrations

Many measurements require data from multiple measurement runs to be combined.
For several, source code adjustments are needed, either in VFLASHSIM (enabling the RS-layer) or in R2F2 (en-/disabling ECC).
Runs for R2F2 require manual renaming of the `fs` column in the resulting csv from `R2F2` to either `R2F2noECC`, `R2F2metaECC`, or `R2F2fullECC`.

To reduce frustration caused by these artifact limitations, sample data is provided.
The paper's figures can be created directly from this data; alternatively, partial benchmark runs can be compared to this data to test reproducibility.

As mentioned below, the exhaustive fault injection into LittleFS and YAFFS (Figure 6) involves very long execution times and huge amounts of data.
Instructions for running the experiment are nevertheless provided, and a "point of interest" is noted.
There is no sample data and no visualization script available for Figure 6.

Any benchmark can be run for only one (or multiple) specific file systems by using environment variables, as in `FILE_SYSTEMS=R2F2` or `FILE_SYSTEMS=LFS,R2F2`.

# Recreation of data
## Sequential read and write
### Figure 3

Ensure that `ECC_ON_METADATA` and `ECC_ON_DATA` are *not* defined (i.e. comment out the respective lines in `R2F2/r2f2_defines.h`). Then run:

``` sh
./build/flash-playground bench/fast27-ae/readwrite.yaml > data/figure3.csv
```

Figure 3 can be (re-)created with the following script.
When no argument is passed, it uses the sample csv.
NOTE: The script assumes the first csv column names the R2F2 configuration "R2F2noECC", so this requires manual adjustment.

``` sh
cd data
python3 figure3.py figure3.csv
open figure3.pdf # or similar
```

### Figure 4

Similar to figure 3 but requires code adjustments:

- For RS layer variants, change `VirtualNORFlash flash` to `VirtualECCNORFLash flash` in `main.cpp`.
- For R2F2 variants, define `ECC_ON_METADATA` and `ECC_ON_DATA` in `R2F2/r2f2_defines.h`

Data from all runs should be combined into one csv, with appropriate naming of the R2F2 variants (see sample data).

## Mount (Figure 5)

Set the appropriate configurations as for Figures 3 and 4, then run:

``` sh
./build/flash-playground bench/fast27-ae/mount.yaml
```

As with Figure 4, data from multiple runs should be combined into one csv.

## Exhaustive FI (Figure 6)

As this involves 2^27 (~134M) fault injection runs, and the simulator is currently not optimized for parallel execution, this takes very long (days) to complete, and results in multiple GiB of output.
Nevertheless, the experiment can be run as follows:

``` sh
FLASH_SIZE=16777216 FILE_SYSTEMS=LFS,YAFFS ./build/flash-playground bench/fast27-ae/fi.yaml
```

For partial experiments, the range in the yaml file can be adjusted, or the whole thing replaced with a list of bit locations like

``` yaml
variable: location
values: [4242, 48879]
steps:
# ...
```

For example, the bit location `57917920` causes a mount error for YAFFS.

## Random FI
### Figure 7

Configure R2F2 as for Figure 3, then run the following (for each file system):

``` sh
FILE_SYSTEMS=YAFFS ./build/flash-playground bench/fast27-ae/fi_rnd.yaml
```

For faster output, the repeat count can be reduced from 10000.

### Figure 8

Enable ECC in R2F2 as for Figure 4, then run the following for each configuration, with the burst_length adjusted in `fi_rnd.yaml`:

``` sh
FILE_SYSTEMS=R2F2 ./build/flash-playground bench/fast27-ae/fi_rnd.yaml
```
