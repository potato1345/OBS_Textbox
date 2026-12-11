# Building

Requirements: CMake 3.28+, a C++17 compiler (MSVC 2022, Xcode, GCC), Qt 6. The presets download OBS and its dependencies.

```bash
cd plugin
cmake --preset windows-x64          # macOS: macos · Linux: ubuntu-x86_64
cmake --build build_x64 --config RelWithDebInfo
ctest --test-dir build_x64 -C RelWithDebInfo
```

Install into an OBS folder:

```bash
cmake --install build_x64 --config RelWithDebInfo --prefix "C:/Program Files/obs-studio"
```

Releases are built by [GitHub Actions](../.github/workflows/build.yml) for Windows, macOS and Linux when a `v*` tag is pushed.

## Layout

```
plugin/src/          C++ sources (dock, import, AI, HTML, state)
plugin/src/tests/    unit tests and samples
plugin/templates/    overlay templates
plugin/data/         index.html, locale, animations, examples
plugin/scripts/      check-prereq.ps1
docs/                documentation
```

## Translations

UI texts live in `plugin/data/locale/<language>.ini` (`en-US.ini`, `de-DE.ini`). OBS picks the file for its language and falls back to English. To add a language, copy `en-US.ini`, translate the values and keep the keys. Avoid straight double quotes inside values. The unit tests check that `en-US.ini` and `de-DE.ini` have the same keys.
