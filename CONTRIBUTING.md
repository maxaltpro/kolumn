<!--
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: CC0-1.0
-->

# Contributing to Kolumn

Kolumn is at an early stage, so the most valuable help right now is using it
and reporting what goes wrong: [bug reports](https://github.com/maxaltpro/kolumn/issues),
questions and testing with your own workbooks. A bug report is most useful with
the steps to reproduce it and, if possible, a file that shows the problem.
Issues are public, so remove anything private from a file before attaching it.
Pull requests are welcome too. Building is described in the [README](README.md).

## Source layout

Kolumn follows the conventions of KDE applications such as Dolphin and Ark:
lowercase file names, one class per file, settings through KConfigXT, CMake with
extra-cmake-modules.

```
src/core/          document model, formula engine, number formats (no widgets)
src/core/formula/  tokenizer, parser, evaluator, function library
src/io/            .xlsx and .ods readers and writers
src/gui/           main window, sheet view, formula bar, File view, printing
src/gui/ribbon/    the Office-style ribbon
src/gui/dialogs/   Format Cells, Insert Function, Paste Special, Options
src/colorschemes/  Malachite, Kolumn's own color scheme
autotests/         unit, GUI, rendering and round-trip tests
icons/             application icon
doc/               handbook
```

## Coding style

KDE Frameworks coding style, enforced with clang-format:

```sh
cmake --build build --target clang-format
```

CMake installs a git pre-commit hook that checks the formatting of staged changes.

## Tests

```sh
ctest --test-dir build --output-on-failure
```

Changes should also pass under AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DECM_ENABLE_SANITIZERS='address;undefined' \
    -DCMAKE_CXX_FLAGS='-fno-omit-frame-pointer -fno-sanitize-recover=undefined'
cmake --build build-asan
ASAN_OPTIONS=verify_asan_link_order=0 \
LSAN_OPTIONS=suppressions=$PWD/autotests/lsan.supp \
    ctest --test-dir build-asan --output-on-failure
```

`verify_asan_link_order=0` is needed where the desktop preloads a library (as
KDE neon does); the suppressions cover fontconfig's caches.

GitHub Actions runs the tests, the sanitizer build and the formatting, REUSE,
AppStream and desktop file checks on every push and pull request
(`.github/workflows/ci.yml`).

## Project rules

- **Dependencies:** Qt 6 and KDE Frameworks 6, optionally Boost. Anything else
  only when a real Microsoft Excel feature needs it. No bloat: nothing that
  provides nothing useful, duplicates the underlying stack or props up hacks.
  Tools used only by tests must not become build or runtime dependencies.
- **Colors:** the user interface takes all its colors from the active color
  scheme, including the accent color. Kolumn has no colors of its own outside
  its icon and the Malachite scheme. Document content (cell fills, fonts, tab
  colors) is shown as authored.
- **Licensing:** every file starts with SPDX headers, following
  [REUSE](https://reuse.software/):

  ```
  SPDX-FileCopyrightText: 2026 Your Name <you@example.org>
  SPDX-License-Identifier: GPL-3.0-or-later
  ```

  Use `GPL-3.0-or-later` for code, `BSD-2-Clause` for CMake files and `CC0-1.0`
  for trivial files (configuration, metadata, test data). Files that can't carry
  a header are covered in `REUSE.toml`.
