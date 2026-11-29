---
name: build-and-test
description: Use when building angelscript-dap through an embedder, running CTest, or running the cppdap patcher unit tests.
---

# Build and Test

## Core build and tests (through `angelscript-debugger-example`)

`angelscript-dap` requires a parent CMake project that provides an `angelscript` target (or `ASDEBUGGER_ANGELSCRIPT_TARGET`), and defaults `ASDEBUGGER_BUILD_TESTS` to `OFF` in `CMakeLists.txt`. Starting from a clean `angelscript-dap` checkout (matching `CONTRIBUTING.md` and `.github/workflows/ci.yml`):

1. Clone `angelscript-debugger-example` with its `external/angelscript` submodule:
   ```sh
   git clone --recursive https://github.com/angelscript-tools/angelscript-debugger-example.git ../angelscript-debugger-example
   ```
2. Configure, passing an explicit path to the `angelscript-dap` checkout (`-DASDEBUGGER_DIR="$PWD"`) and `-DASDEBUGGER_BUILD_TESTS=ON` so both `host-adapter-test` and `cppdap-patch-test` are enabled:
   ```sh
   cmake -S ../angelscript-debugger-example -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
     -DASDEBUGGER_DIR="$PWD" -DASDEBUGGER_BUILD_TESTS=ON
   cmake --build build --parallel 4
   ctest --test-dir build --output-on-failure
   ```

## CMake options (`CMakeLists.txt`)

- `ASDEBUGGER_STD_ADAPTER=ON`: builds `src/adapters/std_host_adapter.cpp` (requires `ASDEBUGGER_STD_ADDON_DIR` pointing to `sdk/add_on`).
- `ASDEBUGGER_ANGELSCRIPT_TARGET=<target>`: overrides the default `angelscript` target name.
- `ASDEBUGGER_CORE_COMPILE_OPTIONS=<opts>`: extra private compile options (for example `-m32`).
- `ASDEBUGGER_BUILD_TESTS=ON`: enables `host-adapter-test` and `cppdap-patch-test` (`OFF` by default unless enabled by the parent project or CLI flag).

## Standalone Python tests

```sh
python -I -m unittest discover -s scripts/tests -p "test_*.py"
```

## Expected result

- `cmake --build` succeeds with zero warnings; `ctest` runs and passes `host-adapter-test` and `cppdap-patch-test` (plus example tests).
- Standalone `unittest` passes `test_patch_cppdap.py`.

## Rules

- Keep C++20 RAII style (`.clang-format`, `.clang-tidy`) and Python style (`ruff.toml`).
- Only the user commits, pushes, or tags.
