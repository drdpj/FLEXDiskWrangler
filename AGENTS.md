# AGENTS.md - working on FLEX Disk Wrangler

Read this before changing code: what the program is, where things are, the rules that must not be broken, and how
to build and test. Two companion documents hold the detail:

* **[docs/disc-format.md](docs/disc-format.md)** - the facts about FLEX discs, how sure we are of each, and the real
  discs they were seen on. Read it before touching `flexdisk.*` or detection.
* **[docs/uniflex-format.md](docs/uniflex-format.md)** - the same for UniFLEX discs, from TSC's kernel and formatter
  sources. Read it before touching `uniflexfs.*`.
* **[docs/testing.md](docs/testing.md)** - every test and the data it uses.

The plan for this program (decisions, the sample discs, the series) is in the workspace's `design/plan/flex.md`.

## What this is
A Qt 6 / Qt 5.15 (C++17) desktop tool for TSC FLEX disc images (6800 FLEX 2, 6809 FLEX 9), the third program of the
family with Acorn Disk Wrangler and CP/M Disk Wrangler, built on **DiskWranglerCore as it is** (owner, 15 Nov 2026).
One disc per window. It lists, views, extracts, drags out and copies files, and checks the disc (series flex-1); it
adds, deletes, renames and protects files, changes the volume name and number, makes new discs and copies a boot
loader from another disc (series flex-2), every change **as FLEX's own file management system makes it**
(`docs/disc-format.md`, "How FLEX writes"). It also reads **UniFLEX** discs (series uniflex-1: the tree, the files, the
check of the whole file system) and changes them as UniFLEX's kernel and utilities do (series uniflex-2: files,
directories, renames and moves of files, access, owners, the SIR's names, new discs as TSC's formatter makes them).

* **Licence and headers.** GPLv3-or-later. Every source file starts with the header naming
  `Copyright (C) 2026 Daniel Jameson` (`#` comments for scripts and build files); put it on any new file.
* **Other people's work** goes in `THIRD-PARTY-NOTICES.md` with its terms; material only consulted for facts in its
  "Consulted" table.
* **Never commit third-party disc images**: the tests read the sample discs from outside the repo, and make their own
  synthetic ones (`tests/flex_check.py make`).
* **`core/` is the git submodule DiskWranglerCore**, shared with Acorn and CP/M Disk Wrangler and pinned to a tag (clone with
  `--recurse-submodules`, or `git submodule update --init`; v1.1.1 was the first with this program's installer AppId).
  Never edit files under `core/` from here; a change the core needs is the owner's decision (the plan says to stop and ask).

## Source map
**[docs/source-map.md](docs/source-map.md)** has one row per source file (program in `src/`, tests in `tests/`, and the
parts of `core/` this program leans on): what it holds and how the pieces fit. Don't read it whole: `grep -n` it for
the file or topic you need, then read that row.

## The rules that must not be broken
1. **Nothing is written to the file except by `Container::commit()` / `saveAs()`**; filesystem code stages writes.
2. **Validate before writing**: `OpenedDisc::save` runs `check()` and refuses on any error, refuses if the file
   changed on disk since it was opened, and the written copy is read back and checked (`checkWritten`).
3. **A disc that fails `check()` is read-only** (`OpenedDisc::readOnlyWhy`), and a file whose chain is broken can't be
   read (its `problem` says why): the program never guesses where a broken chain goes.
4. **No rollback of its own, and a faithful `reload()`**: changes go through `Disc::transact`; `reload()` must give
   exactly the state a change left in memory (every `Disk` change ends by reading the disc again; `voltest` compares).
   Changing the disc outside `FlexVolume` (the boot loader) is done in a transaction too.
5. **Files go out as stored** (owner, 15 Nov 2026): no conversion of text on Extract, drags or Copy.
6. **UniFLEX behaviour follows UniFLEX itself** (series uniflex-2): how a change is made (which blocks and fdns are
   taken and freed and in what order, where a new entry goes, the free lists and the SIR after it, a new disc) is
   settled from TSC's kernel, utility and formatter sources and recorded in `docs/uniflex-format.md` ("How UniFLEX
   writes", "A new disc", "Where the program chooses") before the program does it; it was checked against UniFLEX
   3.14 running in MAME (the workspace's `design/test-scripts/mame-uniflex`). `tests/uniflex_check.py` holds the
   program to it: its reader (`compare`, `samples`) and its model of the kernel (`writes`, byte for byte). A UniFLEX
   disc with check errors, or a file shorter than its volume, is read-only.
7. **FLEX behaviour follows FLEX itself**: anything about how FLEX writes (deletion, where new entries and sectors go,
   the SIR after a change, new discs) is settled from FLEX on the sample system discs (FLEX 2.0 and three FLEX 9s,
   disassembled; the FMS's source on FLX505), and recorded in `docs/disc-format.md`, before the program does it.
   `tests/flex_check.py writes` holds the program to it byte for byte.
8. **No TSC code in the program**: FLEX's boot loader is copied from a disc the user has, never carried.

## The window (kept in step with the family)
Menus, button bar and context menu in the family's order (CP/M Disk Wrangler's docs/window.md): File: New
window, New disc image, Open | Save, Save as, Revert | Create local config file | Close, Quit. Edit: View (F3), Extract
to folder (Ctrl+E) | Add files, New directory (F7, as Acorn's; UniFLEX discs only) | Copy, Paste | Rename (F2), Properties
(Alt+Return), Delete, Undelete | Volume name. View: Show deleted files (core v1.8.0). Tools: Check disc (Ctrl+K), Disc map, Clear unused space, Disc information (Ctrl+I) |
Copy boot loader from, Link boot loader to file | Keep a .bak copy when saving. Buttons: View, Extract, Add files, New dir, Rename, Properties,
Delete. The context menu has Undelete after Delete. `guitest` asserts the order and the menu bar (File, Edit, View,
Tools, Help). Window title `<file> * - FLEX Disk Wrangler`. On a UniFLEX disc, files copied in
go to the folder selected (or the selected file's folder), or the one dropped on (a drop below the rows: the root, never
the row being dragged). Dragging within a UniFLEX tree moves (a name the folder already has is refused, never replaced).

## Build
```
qmake flexdiskwrangler.pro && make -j$(nproc)     # or: cmake -S . -B build && cmake --build build -j$(nproc)
qmake flexdw.pro && make -j$(nproc)               # the console program, in its own build folder
```
A new source file goes in both `.pro` files that need it, `CMakeLists.txt`, and any `tests/*.pro` that builds it.
**Qt 6 and Qt 5.15 must both keep building.** `version.pri` / `version.cmake` are the family's identical copies
(APP_VERSION from `git describe`). No source file may have the name of one of the core's (qmake puts every object
in one folder).

CI: `.github/workflows/build.yml` is the family's shared workflow, identical in the three repos (Windows, macOS and
Linux packages on every push; a release on a `v*` tag, with a Windows installer, whose AppId for this program is in the
core's `ci/installer.iss` since v1.1.1). The details for people are in `core/docs/building.md`; a 32-bit Windows 7
build (not tried yet) in `core/docs/building-windows-32bit.md`.

* **Code checks.** `bash core/ci/lint.sh` (the workflow's `lint` job): no compiler warnings, nothing from clazy level 1, and
  no function over 100 lines (one that is still a single thing says why, and is marked NOLINT). A hint that doesn't fit
  is silenced on its line, with the reason.

## Test
```
tests/run_all.sh <build dir> [<the sample FLEX discs' folder> [<the UniFLEX sample discs' folder>]]
```
ends "ALL PASSED". It needs Python 3. [docs/testing.md](docs/testing.md) lists each test.
