---
name: release
description: Use when preparing or verifying a tagged release of angelscript-dap.
---

# Release

## Pre-release checklist

1. Update `project(angelscript_dap VERSION X.Y.Z LANGUAGES CXX)` in `CMakeLists.txt`.
2. Add a `## [X.Y.Z]` section to `CHANGELOG.md` following Keep a Changelog with a `**Full Changelog**` link.
3. Verify the full build and tests pass through `angelscript-debugger-example` and `scripts/tests/`.

## Release workflow (`.github/workflows/release.yml`)

Triggered when the user pushes tag `vX.Y.Z`:

1. Checks that `CMakeLists.txt` declares `project(angelscript_dap VERSION X.Y.Z `.
2. Extracts the `## [X.Y.Z]` section from `CHANGELOG.md` into `notes.md`.
3. Creates `dist/angelscript-dap-vX.Y.Z.zip` via `git archive` and fails if any `.gif`, `.png`, `.mp4`, `.log`, `scripts/demos`, or `.github` files are included.
4. Publishes the GitHub Release with `gh release create "$GITHUB_REF_NAME" dist/*.zip --title "$GITHUB_REF_NAME" --notes-file notes.md`.

## Rules

- Keep `docs/*.es.md` in sync with English documentation updates.
- Never include personal paths, emails, or usernames in `CHANGELOG.md` or source archives.
- Only the user commits, tags, or pushes.
