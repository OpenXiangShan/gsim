# Building GSIM on Linux

Install [Clang](https://clang.llvm.org/) 19+, GNU Make, Flex, Bison and the [GMP](https://gmplib.org/)
development files. On Debian or Ubuntu, install Clang separately and run
`sudo ./scripts/install-dependencies.sh` from the repository root for the other dependencies.
Use `CXX=/path/to/clang++` to select a specific compiler.

Only the [RISC-V examples](../README.md#quick-start) need `make init`, which fetches the
designs over SSH. Install `bzip2`, `time` and `util-linux` to unpack and run them.

## Choose a build

| Goal | Command | Output |
| --- | --- | --- |
| Local development | `make build-gsim` | `build/gsim/gsim` |
| Fully static CLI | `make STATIC=1 BUILD_DIR=build/static build-gsim` | `build/static/gsim/gsim` |
| Optimized Linux CLI | `make RELEASE=1 build-gsim` | `build/release/gsim/gsim` |
| Installable CLI wheel | `make RELEASE=1 wheel` | `build/release/xs_gsim-*.whl` |

Add `-j"$(nproc)"` for parallel builds. Use a fresh `BUILD_DIR` when changing compilers,
flags or `GSIM_VERSION`: Make does not track these changes. Run `make fir-tests` for
the [FIR regression suite](../test/README.md).

## Release builds

`STATIC=1` needs static archives for all dependencies. With `RELEASE=1`, the
[release rules](../mk/release.mk) link GMP and jemalloc statically and use the system
C and C++ runtimes. Install GNU Make 4.3+, LLD matching Clang, `curl`, `xz`, `bzip2`, `m4` and Perl.

The `wheel` target builds the CLI first, then packages it using Python 3.10+ with `venv`.
To target `manylinux_2_35`, use the container image from the [release workflow](../.github/workflows/build-release.yml)
on the [target architecture](../README.md#prerequisites). Pass `GSIM_VERSION=0.1.0` to Make
to set the version of both the CLI and the wheel.

## Install a local wheel

Download the wheel for your architecture from [GitHub Releases](https://github.com/OpenXiangShan/gsim/releases)
or use the one in `build/release/`. Activate a virtual environment and run the following
in the directory containing the wheel:

```sh
python -m pip install --no-index --find-links=. xs-gsim
gsim --version
```

## Publishing from CI

For a stable release, add exactly one of `release:patch`, `release:minor` or `release:major`
to the PR before merging. After CI passes, the workflow creates a GitHub release and uploads
its verified wheels to PyPI. Merges without a release label produce dated binary snapshots.
