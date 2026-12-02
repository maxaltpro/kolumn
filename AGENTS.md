<!--
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: CC0-1.0
-->

# AGENTS.md

Instructions for coding agents working on Kolumn, whether for the maintainer or a
contributor. They are the project's established guidelines; follow them as rules.
Human contributors: the same rules are in [CONTRIBUTING.md](CONTRIBUTING.md),
which also has the build, test and sanitizer commands, the source layout and the
coding style.

## The project

Kolumn is a spreadsheet application for KDE Plasma, written in C++ with Qt 6 and
KDE Frameworks 6. It looks and works like Microsoft Excel, and opens and saves
`.xlsx` and `.ods` files. It must feel native to Plasma, not like an Office clone.

**Scope.** Kolumn follows Microsoft Excel and never goes beyond it:
- No core feature that isn't compatible with Microsoft Excel. The only permitted
  differences are being a Qt/KDE application and minor UI/UX adjustments that
  integrate the Microsoft Excel-inspired UI/UX into Plasma.
- Features come in order of how popular and widely used they are in Microsoft
  Excel: essential first, then non-essential but popular, then the least used.
  Features too niche or unknown to regular Microsoft Excel users may deliberately
  be left out.
- Once at feature parity, Kolumn doesn't race ahead with features of its own: the
  work becomes maintenance, bug fixing, keeping up with new Qt and KDE Frameworks
  releases, and Plasma integration improvements.

**Cycle.** Features arrive in small sprints, each followed by a freeze for
extensive QA, bug fixing and stability work, so that every bug can be traced to
a small set of changes. Never add features during a freeze unless the maintainer
asks for one. Current phase: the 0.2 sprint, the essential features, one at a
time, each with tests and its own commit proposal: AutoFilter and the Sort dialog,
CSV/TSV, conditional formatting, data validation, tables, charts, defined names,
comments and notes, hyperlinks. The less used features wait. A GitHub Actions
test pipeline and distribution through package managers come later.

**Offline.** Kolumn is fully offline: no telemetry and no network access of its
own, ever.

## File formats

The set of formats is frozen; don't add others.
- **Open and save:** Office Open XML (.xlsx, .xlsm, .xltx, .xltm; macro code is
  kept, never run), OpenDocument (.ods, .ots), delimited text (.csv, .tsv; saving
  writes the active sheet only, as Microsoft Excel does).
  Known gap, to fix later: saving currently drops the macro code (`vbaProject.bin`)
  and the sheet code names that macros refer to.
- **Open only:** .xls (Excel 97–2003, [MS-XLS]); saving goes to .xlsx.
- **Refused:** everything else (.xlsb, pre-97 .xls, .numbers, .fods, Excel 2003 XML,
  SYLK, DIF, Lotus, Quattro, .gsheet). Identify the format by content, not
  extension, and say: "This is a [format] file, which Kolumn can't open. Save it as
  .xlsx or .ods in the program that made it." Don't recommend other programs.

## Dependencies

Build on Qt 6 and KDE Frameworks 6 (any of their libraries), optionally Boost.
Anything else only when a real Microsoft Excel feature needs it (such as Python,
for Python in Excel). Avoiding bloat is one of the reasons Kolumn exists. Bloat
means a dependency that:
- provides nothing useful to the application;
- duplicates what the underlying stack (Qt, KDE Frameworks, the compositor)
  already provides;
- only exists to prop up structural hacks;
- is unrelated to the application (a packaging oversight).

Accessibility dependencies (AT-SPI, screen reader support) are welcome.
- Tools used only by tests, such as LibreOffice for checking output files, must
  never become build or runtime dependencies.

## Identity and licensing

- The domain is `maxalt.pro`: the app ID and D-Bus name are `pro.maxalt.kolumn`.
  Kolumn is not affiliated with KDE. Never use kde.org domains, KDE's bug tracker,
  or "KDE" as the developer. `KAboutData` defaults its bug address to KDE's, so
  always override it. Bug reports go to the GitHub issues.
- Every file has REUSE/SPDX headers. Code is `GPL-3.0-or-later`; never add
  GPL-2.0 identifiers. CMake files are `BSD-2-Clause`, trivial files (configuration,
  metadata, test data, screenshots) are `CC0-1.0`, and the Breeze-derived icon is
  `LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL`. Files that can't carry a header
  are covered in `REUSE.toml`.
- C and C++ headers align the asterisks under the opening `/*`:

  ```
  /*
   * SPDX-FileCopyrightText: 2026 Your Name <you@example.org>
   * SPDX-License-Identifier: GPL-3.0-or-later
   */
  ```

## Naming Microsoft Excel and trademarks

- Write "Microsoft Excel", never bare "Excel", in UI text, code comments, docs and
  commit messages. Bare "Excel" is fine only for a repeat mention in the same
  sentence. This makes Microsoft's ownership clear to users, and the name easy to
  spot when skimming code.
- Search keywords (desktop file `Keywords`, AppStream `<keywords>`) use plain
  "excel", because that is what people search for. MIME types stay as they are.
- The trademark notice is one short paragraph with only the necessary disclaimers:
  Microsoft's "trademarks of the Microsoft group of companies" footnote, and that
  Kolumn is not affiliated with or endorsed by Microsoft or KDE e.V. It exists in
  exactly two places, kept identical: README.md and `KAboutData::setOtherText` in
  `src/main.cpp`. Don't repeat it anywhere else.
- The About dialog's short description is "Spreadsheet editor for KDE Plasma".

## Copying Microsoft Excel's behavior

Behavior meant to mirror Microsoft Excel must be checked against a source, never
taken from memory. Verify that the page actually says what you claim, and put at
least one URL in the commit description. Sources, in order of preference:
1. Microsoft's own documentation (support.microsoft.com, learn.microsoft.com);
2. Microsoft forums (Tech Community, Microsoft Q&A answers) and Microsoft MVPs;
3. established Microsoft Excel sites (such as Exceljet, Excel Off The Grid,
   Contextures). Be strict: never cite content farms, SEO or ad pages, or random forums.

## Colors and theming

- The UI takes every color from the active color scheme, including the accent
  color. Never hard-code UI colors; derive them from `QPalette` or `KColorScheme`.
- Green appears only in the app icon and the Malachite color scheme.
- Exception: workbook content (cell fills, fonts, sheet tab colors, print output)
  keeps the formatting stored in the file, whatever the color scheme.
- When overriding palette roles, set only those roles (start from
  `setResolveMask(0)`); a full palette copy stops the widget from following scheme
  changes. Qt sends `ApplicationPaletteChange` to windows only, so child widgets
  react to `PaletteChange`.
- Animations follow Kirigami's timings, multiplied by `AnimationDurationFactor`
  from kdeglobals (0 turns them off).

## Settled UI decisions

Don't undo these without the maintainer's approval:
- **Title strip** (`TitleStrip`): KWin draws the title bar, so the controls Microsoft
  Excel puts there (Quick Access Toolbar, Search, Settings) live in a strip right
  under it. The strip has the title bar's exact colors under every color scheme,
  for the active and the inactive window. No spacing between the title bar and the
  strip, a little spacing between the strip and the ribbon. It is hidden on the
  welcome screen.
- **File tab:** a real ribbon tab that opens the File view (Backstage), set apart
  from Home by a centred separator. No icon: a hamburger icon would promise a
  dropdown menu, and the Settings button already plays that role.
- **File view sidebar:** window colors with a gentle accent (a light accent tint
  for the selection and an accent bar). Only Malachite gets the full green sidebar,
  to match its green title bar.
- **Row headers** are as wide as the row numbers on screen; the Select All corner
  has a larger triangle, as in Microsoft Excel.
- **Sheet tabs** take only the width the tabs need; the scroll bar gets the rest.

## Workflow

- **Never commit or push on your own.** When a change is ready, leave it
  uncommitted and propose a commit: a short title, a description if needed, and
  the version bump (or "no bump" with the reason). Commit only on an explicit yes.
  Approval doesn't carry over to later changes. Push only when explicitly asked.
  Read-only git commands are fine.
- **Commit messages are extremely laconic:** a short title; a body of one or two
  short lines only when something truly isn't obvious, or to cite a source.
- **Versioning** (`MAJOR.MINOR.PATCH`):
  - PATCH: every bug fix or small addition.
  - MINOR: a new feature area (a new dialog, ribbon group or file format capability),
    a compatibility break (settings, recovery files, saved workbooks, removed
    features), the end of a roadmap phase, or when the maintainer asks for a MINOR
    bump after a given commit. Resets PATCH to 0.
  - MAJOR: only when the maintainer explicitly declares a release worthy of it.
  - No bump for changes that don't alter the built app: docs, comments, tests, CI,
    formatting.
  - A bump changes `project(VERSION)` in `CMakeLists.txt` and `<releaseinfo>` in
    `doc/index.docbook`, together with the change itself. AppStream `<release>`
    entries and `vX.Y.Z` git tags are only for versions actually published.
- **Before proposing a commit:** the code is formatted (clang-format), and all tests
  pass, including under AddressSanitizer and UndefinedBehaviorSanitizer, as described
  in CONTRIBUTING.md. Run tests with `ulimit -c 0`, or a crashing test opens
  Plasma's crash reporter.

## This file

- AGENTS.md is the single, tool-neutral source of these instructions. Don't add
  tool-specific copies (`CLAUDE.md`, `GEMINI.md`, rule directories).
- It contains only guidelines the maintainer has explicitly established. Don't add
  guesses, such as a vision or goals that weren't stated.
- Hard limit: 200 lines. If adding a guideline takes the file past it, rephrase
  the new and/or existing guidelines until it fits.
