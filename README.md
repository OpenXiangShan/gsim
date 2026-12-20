# GSIM: A Fast RTL Simulator for Large-Scale Designs

GSIM compiles FIRRTL and CHIRRTL designs into C++ simulation models.

## Prerequisites

+ Run `pip install xs-gsim` to install the `gsim` command on Linux. You can also [install a local wheel](docs/build.md#install-a-local-wheel).
+ Linux releases require glibc 2.35+ and the system C++ runtime. The `x86_64` build requires **x86-64-v3** (pip cannot check CPU features); `aarch64` targets Armv8-A.
+ See the [build guide](docs/build.md) for source dependencies and build options.

## Quick Start

+ GSIM provides 4 RISC-V cores ready for simulation: [ysyx3](https://ysyx.oscc.cc/), [Rocket](https://github.com/chipsalliance/rocket-chip), [BOOM](https://github.com/riscv-boom/riscv-boom), [XiangShan](https://github.com/OpenXiangShan/XiangShan).

+ Run a simulation from a source checkout:
    ```sh
    make init
    make run dutName=ysyx3
    ```
+ Set `dutName` to `ysyx3`, `rocket`, `small-boom`, `large-boom`, `minimal-xiangshan` or `default-xiangshan`.

## Usage

+ Run `gsim --dir build/model design.fir` to compile a design to C++. Try [test/signed-head.fir](test/signed-head.fir) as a small input.
+ Run `gsim --help` for all options. See the [C++ harness](emu/emu.cpp) for an example of driving a model.
+ To build from source, run `make build-gsim` and use `build/gsim/gsim` in place of `gsim`.

## Debug logs & dumps

+ By default `gsim` runs quietly (`LogLevel=0`, dump disabled). Enable lightweight stage logs with `--log-level=1` (prints pass begin/end). Use `--log-level=2` for verbose constant-analysis traces; expect a lot more stderr.
+ Graph dumps: `--dump` turns on both DOT and JSON dumps for every stage; `--dump-json` / `--dump-dot` turn on a single format. Combine with `--dump-stages=a,b,c` to limit which stages emit (e.g., `AfterSplitNodes,ConstantAnalysis`). Set `--dir=tmp-out/gsim-dumps` to choose the output directory.
+ Extra debugging artifacts: `--dump-assign-tree` includes assignTree structure in JSON dumps; `--dump-const-status` writes `<name>_<stage>_ConstStatus.json` with per-node constant-analysis status.
+ Example: `gsim --dir tmp-out/gsim-dumps --dump --dump-stages=AfterSplitNodes,ConstantAnalysis --dump-assign-tree --log-level=1 ready-to-run/TestHarness-rocket.fir`


## Papers and Presentations
### GSIM: Accelerating RTL Simulation for Large-Scale Design
Lu Chen, Dingyi Zhao, Zihao Yu, Ninghui Sun, Yungang Bao

Design Automation Conference (DAC), 2025

[Paper PDF](https://github.com/jaypiper/simulator/blob/master/docs/dac-gsim.pdf) | [Slides](https://github.com/jaypiper/simulator/blob/master/docs/2025-6-26-dac.pdf) | [Chinese Slides](https://github.com/jaypiper/simulator/blob/master/docs/2025-4-9.pdf)
