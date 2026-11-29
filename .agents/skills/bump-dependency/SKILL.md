---
name: bump-dependency
description: Use when updating the fetched cppdap dependency or verifying downstream AngelScript version assumptions in angelscript-dap.
---

# Bump Dependency

## Dependency layout

`angelscript-dap` has no `.gitmodules`. Instead:
- `CMakeLists.txt` fetches `google/cppdap` (with submodule `third_party/json`) via `FetchContent_Declare(cppdap ...)`. Because `google/cppdap` has no release after `dap-1.58.0-a`, `GIT_TAG` is pinned to a commit SHA of `main` (`6464cd7bd0a5639b11902055ca607b53915833fc`) with an explanatory comment, and CMake runs `scripts/patch_cppdap.py` during configure.
- AngelScript itself is provided by the embedding project (`angelscript` target or `ASDEBUGGER_ANGELSCRIPT_TARGET`), requiring AngelScript 2.36.0 or later.

## Steps to update `cppdap`

1. Update `GIT_TAG` to the new commit SHA (and update the comment above it) in `CMakeLists.txt` inside `FetchContent_Declare(cppdap ...)`.
2. Configure and build from a clean build directory using the recipe in [build-and-test](../build-and-test/SKILL.md) (`-DASDEBUGGER_DIR="$PWD" -DASDEBUGGER_BUILD_TESTS=ON`) so `FetchContent` checks out `cppdap` and runs `scripts/patch_cppdap.py`.
3. Confirm the patch in `scripts/patch_cppdap.py` actually applied:
   - Read the CMake configure output from `scripts/patch_cppdap.py`. On a fresh fetch it must print `Successfully patched cppdap socket.cpp to eliminate self-deadlock.`
   - When the target pattern is not found, `scripts/patch_cppdap.py` prints `cppdap socket.cpp already patched or pattern not found.` and still exits 0, so a successful configure alone does not prove the patch applied.
   - Check the fetched `build/_deps/cppdap-src/src/socket.cpp` to confirm `bool failed = false;` and `if (failed) { shared.reset(); }` are present outside `shared->lock(...)`. If upstream `src/socket.cpp` changed, update `scripts/patch_cppdap.py` and `scripts/tests/test_patch_cppdap.py`.
4. Update `docs/THIRD_PARTY.md` if license notices or dependency details changed.
5. Run `ctest --test-dir build --output-on-failure` and `python -I -m unittest discover -s scripts/tests -p "test_*.py"` (see [build-and-test](../build-and-test/SKILL.md)).

## Expected result

- CMake configure prints `Successfully patched cppdap socket.cpp to eliminate self-deadlock.` on a fresh fetch, fetched `src/socket.cpp` contains the deadlock fix, and both C++ and Python tests pass.

## Rules

- Do not commit `build/` or fetched dependency directories.
- Only the user commits, pushes, or tags.
