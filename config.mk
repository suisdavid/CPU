# Optional machine configuration. Command-line assignments take precedence.
# Set executables to a single path/name; use a wrapper script for extra arguments.
# Keep machine-specific absolute paths out of your OJ submission.

PYTHON ?= python3
CXX ?= g++
AR ?= ar
BUILD_MAKE ?= make

# Course hardware tools (Linux x86-64 / x86-64 WSL2).
# Set APPIMAGE= to use only native tools.
APPIMAGE ?= $(FRAMEWORK_DIR)/cpu2026-tools-x86_64.AppImage
# Without an AppImage, build uses Verilator on PATH (provided by OJ).
# Explicit overrides always win; an invalid override fails instead of falling back.
VERILATOR ?=
YOSYS ?=
ABC ?=
STA ?=
ASAP7_LIB ?=

# Example native setup:
# APPIMAGE =
# VERILATOR = /opt/verilator/bin/verilator
# YOSYS = /opt/yosys/bin/yosys
# ABC = /opt/yosys/bin/yosys-abc
# STA = /opt/opensta/bin/sta
# ASAP7_LIB = /opt/asap7/lib

# For systems without FUSE, uncomment to extract AppImages at launch:
# export APPIMAGE_EXTRACT_AND_RUN = 1

# Local IPC benchmarks: exactly the 17 CPU-Simulator programs except pi/qsort.
# Set PERF_CASES= on the command line to discover all perf_* cases instead.
PERF_CASES ?= \
	correctness_add_to_100 \
	correctness_array_test1 \
	correctness_array_test2 \
	correctness_basicopt1 \
	correctness_bulgarian \
	correctness_expr \
	correctness_gcd \
	correctness_hanoi \
	correctness_lvalue2 \
	correctness_magic \
	correctness_manyarguments \
	correctness_multiarray \
	correctness_naive \
	correctness_queens \
	correctness_statement_test \
	correctness_superloop \
	correctness_tak

# Optional prebuilt simulator. When set, run/test/perf skip RTL compilation.
# test/perf require the CPU2026-OJ stdin/stdout protocol; perf also requires
# 'CPU2026 cycles=N' on stderr. run requires the framework's positional CLI.
# Plain make / make code always builds RTL; it never copies this simulator.
SIM ?=
# SIM = /absolute/path/to/my-simulator

# Other overrides accepted here or on the command line:
# JOBS = 4
# TESTCASES = /path/to/testcases
# FILELIST = verilog/filelist.f
# BUILD = build
# MODE = opt
# CLOCK_PERIOD_NS = 2.0
# SYNTH_OUT = build/synth
# MAX_CYCLES = 100000000
# LATENCY = 10
# WAVE = trace.vcd
# LOG = run.log
