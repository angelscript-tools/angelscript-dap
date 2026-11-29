# angelscript-dap

Host-agnostic Debug Adapter Protocol (DAP) core (`angelscript_dap` / `asdebugger_core`) for AngelScript 2.36.0 and later.

## Layout

- `src/`: C++20 DAP core (`as_debugger*`, `as_helpers*`, `as_safe_memory.h`, `as_expr_ast.h`) and `src/adapters/` (`std_host_adapter.*`).
- `tests/`: C++ host adapter test (`host_adapter.cpp`).
- `scripts/`: `patch_cppdap.py` (patches fetched `cppdap`), `tests/test_patch_cppdap.py`, and `demos/`.
- `docs/`: English docs and Spanish mirrors (`docs/*.es.md`).
- `CMakeLists.txt`, `.clang-format`, `.clang-tidy`, `.editorconfig`, `ruff.toml`.

## Build and test

The library links against an `angelscript` target supplied by a parent project (`angelscript-debugger-example`). From a clean `angelscript-dap` checkout, clone the example project recursively, pass an explicit path to this checkout via `-DASDEBUGGER_DIR`, and enable `ASDEBUGGER_BUILD_TESTS=ON` (`CMakeLists.txt` defaults it to `OFF`) so `host-adapter-test` and `cppdap-patch-test` are registered:

```sh
git clone --recursive https://github.com/angelscript-tools/angelscript-debugger-example.git ../angelscript-debugger-example
cmake -S ../angelscript-debugger-example -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DASDEBUGGER_DIR="$PWD" -DASDEBUGGER_BUILD_TESTS=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
python -I -m unittest discover -s scripts/tests -p "test_*.py"
```

## Rules

- C++20, RAII, smart pointers, zero warnings; format with `.clang-format` and check with `.clang-tidy`.
- Format Python with `ruff format` (`ruff.toml`); follow `.editorconfig`.
- Never include personal paths, emails, or usernames in any file; keep `docs/*.es.md` in sync with English docs.
- Only the user commits, pushes, or tags.

## Skills

- [build-and-test](.agents/skills/build-and-test/SKILL.md): configure, build, and run C++ and Python tests.
- [bump-dependency](.agents/skills/bump-dependency/SKILL.md): update fetched `cppdap` and verify `patch_cppdap.py`.
- [release](.agents/skills/release/SKILL.md): tag and publish a clean source archive via GitHub Releases.
