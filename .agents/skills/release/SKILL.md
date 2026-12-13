---
name: release
description: >-
  Semantic version bump, changelog curation, and tag-triggered GitHub Release
  procedure for Dell Toolbox. Activate this skill when cutting a new patch,
  minor, or major release or updating release notes.
---

# Dell Toolbox Release Procedure

Releases are triggered exclusively by pushing a `vX.Y.Z` Git tag after updating
the single version source of truth in `CMakeLists.txt`. CI never rewrites or
pushes commits back to `main`.

## Steps

1. **Verify clean state & target version**:
   - Run `git status` to ensure a clean working tree on `main`.
   - Choose the target semantic version `X.Y.Z` (`patch`, `minor`, or `major`;
     each component must be `<= 65535` for Windows PE `VERSIONINFO`).
2. **Update single source of truth**:
   - Update `project(dell-toolbox VERSION X.Y.Z LANGUAGES CXX)` in
     [CMakeLists.txt](../../../CMakeLists.txt).
   - `AppInfo.h` and `app.rc` are generated automatically by CMake
     `configure_file`—do not edit generated version headers manually.
3. **Curate `CHANGELOG.md`**:
   - Inspect user-visible commits since the last tag:
     `git log $(git describe --tags --abbrev=0 --match 'v*')..HEAD --oneline`
   - Prepend a clean `## vX.Y.Z — YYYY-MM-DD` section to
     [CHANGELOG.md](../../../CHANGELOG.md) with `### Changes` (summarizing user-facing
     fixes/features, omitting CI/chore noise) and `### Downloads`.
4. **Local validation (when Qt 6 toolchain is available)**:
   - Configure, build, and run `ctest --test-dir build --output-on-failure`.
   - For HAL/installer changes, run `.agents/skills/win-smoke/SKILL.md` on a
     real Dell G-series Windows machine.
5. **Commit and tag** (push only when explicitly requested by the user):
   - `git add CMakeLists.txt CHANGELOG.md`
   - `git commit -m "chore(release): vX.Y.Z"`
   - `git tag vX.Y.Z`
   - When approved to publish: `git push --atomic origin main refs/tags/vX.Y.Z`.
     The `Windows build and release` workflow will run all MSVC tests, verify
     the staged EXE's `VersionInfo` matches `vX.Y.Z`, run the isolated-`PATH`
     launch smoke test, and publish the portable `.zip` and `-setup.exe`.
