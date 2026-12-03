# ZhiChangSim

ZhiChangSim (知常仿真) is a cross-platform system dynamics modeling and simulation application written in C++17 with Qt 5 Widgets and CMake.

## Name and Purpose

“ZhiChang” (知常) comes from the Tao Te Ching: “知常曰明，不知常，妄作凶。” — understanding enduring patterns brings clarity; acting blindly without that understanding leads to harm.

For a system dynamics tool, this idea means helping users understand the structure, feedback, and long-term behavior of a system before intervening in it. Modeling and simulation are used to expose assumptions and examine consequences rather than to justify arbitrary changes.

[中文说明](README_CN.md)

## Features

- Stock-and-flow diagram editing with variables, clouds, comments, causal arrows, and flow valves.
- Undo/redo, clipboard operations, alignment, routing, inline editing, property panels, and model diagnostics.
- Native `.qds` documents, uncompressed XMILE 1.1 import/export, and import of compatible `.mdl` model files.
- Scalar and array models with Euler and Runge–Kutta 4 integration.
- Named simulation runs, result tables, multi-run charts, causal inspection, and run comparison.
- Built-in functions for time inputs, random distributions, lookups, arrays, delays, queues, and iterative simultaneous equations.
- External time-series input from CSV/TAB/TXT and DAT files.
- Simplified Chinese and English user interfaces.

See [requirement.md](requirement.md) for the current requirements and `docs/design/` for architecture and module designs.

## Requirements

- CMake 3.16 or newer
- A C++17 compiler
- Qt 5.12 or newer with Widgets, Svg, Charts, and LinguistTools
- Eigen 3.4.0, included as a pinned git submodule

## Build

```bash
git submodule update --init --recursive
cmake -S . -B build-zhichangsim-qt5-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=<QT_PREFIX>
cmake --build build-zhichangsim-qt5-release --parallel
```

Set `CMAKE_PREFIX_PATH` to the Qt installation prefix if CMake cannot locate Qt automatically. Eigen is provided by the `3rdparty/eigen` submodule; no system installation is required.

The SDXorg test models are included as ordinary project files under `3rdparty/test-models` and do not require a separate submodule or upstream download.

## Tests

```bash
cmake --build build-zhichangsim-qt5-release --target all-test-targets --parallel
ctest --test-dir build-zhichangsim-qt5-release --output-on-failure
```

To run one suite or test function, use the domain executable and its Qt Test class name:

```bash
build-zhichangsim-qt5-release/tests/core/test-simulation --suite=TestSimulation dataVariables
build-zhichangsim-qt5-release/tests/io/test-io --suite=TestExternalData directArraysAndMissingValues

For XMILE import changes, configure with `QDS_ENABLE_XMILE_CORPUS_TESTS=ON` and run the complete `io-xmile-corpus` test. Profile tools and their commands are indexed in `docs/profile/README.md`.

## Source Layout

```text
src/app/                 Qt Widgets application and diagram editor
src/core/                UI-independent model and simulation core
src/io/                  QtCore-based document and external-data I/O
docs/design/             Architecture and module designs
translations/            Qt Linguist sources; QM files are embedded at build time
3rdparty/test-models/    Fixed SDXorg test-model snapshot
3rdparty/eigen/          Pinned Eigen 3.4.0 submodule
.github/workflows/       Cross-platform CI
```

## License

ZhiChangSim is distributed under the [GNU General Public License v3](LICENSE).
