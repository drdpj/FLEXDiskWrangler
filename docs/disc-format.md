# FLEX discs: what the program knows, and how sure it is

FLEX is Technical Systems Consultants' disc operating system for 6800 (FLEX 2) and 6809 (FLEX 9) computers. This
document is the reference for `src/flexdisk.*`. Each fact says where it comes from: **seen** on the sample discs
(17 real FLEX discs, `testdata/FLEXDisks`, listed in the workspace's `design/plan/flex.md`), **FLEX** (read from
FLEX's own code, below), or **the Guide** (TSC's *6809 FLEX Adaptation Guide*, below).

## Where the facts come from (series flex-2, 15 Nov 2026)

How FLEX writes was settled from FLEX itself, disassembled from the sample discs:

| Source | Disc | What it is |
| --- | --- | --- |
| `FLEX.SYS` | SYS900 | TSC **FLEX 9.0** (6809), linked from the boot at 17/3 |
| `FLEX505.SYS` | FLX505 | FHL Color FLEX **5.0:5** (6809, a licensed FLEX 9) |
| `FLEXDATE.SYS` | SY22_411 | GIMIX **FLEX 2.2** (6809, a licensed FLEX 9) |
| `FMSFLEX.TXT`, `FMSEQU.TXT` | FLX505, FLX503TX | FHL's source of the FMS (file management system), "last mod 2/8/83": a labelled disassembly of TSC's FMS, its labels TSC FLEX 9.0's addresses |
| `NEWDISK.CMD`, `CAT.CMD`, `DISKNAME.CMD` | SYS900 | TSC's disc formatter (SWTPC single density), the catalogue, a volume-name utility |
| `FORMAT.CMD`, `PROT.CMD` | SY22_411 | GIMIX's formatter (single / double density), the protection command |
| `FLEX2.SYS`, `FLEX.SYS`, `FLEX.COR` | FL2_0SWT, FLEX2-01 | TSC **FLEX 2.0** (6800), FMS at `$B400`; FL2_0SWT's boot is linked to `FLEX2.SYS` (1/10) |
| `NEWDISK.CMD` | FL2_0SWT | TSC's FLEX 2 disc formatter |

* The FHL source agrees with `FLEX505.SYS` instruction for instruction (1,085 instructions, every numeric operand). The
  FMS code of FHL 5.0:5 and GIMIX 2.2 is byte-identical. TSC FLEX 9.0's FMS is the same code at slightly different
  addresses; the only differences are a padding `NOP`, `LDB #0` for `CLRB`, and two instructions swapped in
  random-record seeking.
* **FLEX 2.0's FMS is the same in all five images** on FL2_0SWT and FLEX2-01, and it is the 6800 original of FLEX 9's:
  the directory search (`B8ED`), taking a sector (`B7B3`), open for write and the directory's growth (`B9FF`, `BA66`),
  close and the empty file (`BAE8`), delete (`BBEE`, the `$FF` mark at `BBBF`), rename (`BB4E`) and the random map
  (`BC69`) follow the same steps on the same FCB bytes; FLEX 2's NEWDISK writes the SIR at the same places.
  **Everything below about writing holds for FLEX 2.0 and the three FLEX 9s.** The discs agree: FL2_0SWT's two deleted
  files are exactly the last 29 sectors of its free chain, in the order they were deleted, and FLEX2_B's three deleted
  files lie in order near the end of its own.
* FLEX2_A and FLEX2_B are FLEX 2 utility discs with no DOS on them (their boot sector's link is 0/1, not linked).

**FLEX 2.0 running** (16 Nov 2026): TSC FLEX 2.0, booted from FL2_0SWT in Open SIMH's SWTPC 6800 emulator, changed a
disc of every new-disc shape the program makes (copying two files on, renaming one, deleting the other), and left each
image byte for byte as the program's model of the FMS (`tests/flex_check.py`, `Fms`) says. Its COPY dated the copies
the day it ran, not the source's date. (The scripts are in the workspace, `design/test-scripts/flex-simh`: they need
the owner's TSC disc and ROM, so they aren't in this repository.)

**FLEX 9.1 running** (16 Nov 2026): FLEX 9.1, flexemu's own system disc in flexemu, did the same to every new-disc
shape, copying a random-access file as well, and left each image byte for byte as the model says, but for one thing:
it writes a copy of the SIR, as it stands when a file is opened for writing, into track 0 sector 4. TSC FLEX 2.0 and
the FLEX 9s read in series flex-2 never touch sector 4, and nothing reads that copy back, so the program leaves
sector 4 as it is. Its COPY kept the source files' dates. (Scripts: `design/test-scripts/flexemu`.)

**The Guide** (16 Nov 2026): TSC's *6809 FLEX Adaptation Guide* (the FLEX User's Group's copy), for whoever fits FLEX
to new hardware: the disc format (section 2.3), NEWDISK and the SIR (section 9, with the skeletal NEWDISK of
Appendix F), sector interleave (9.4), the boot loader and LINK (8.3), and TSC's disc formats (Appendix B). It agrees
with everything above that it covers, offset for offset; it doesn't describe directory entries, attributes or random
files (it points to the Advanced Programmer's Guide), so those stay as read from the FMS. What it added: sectors are
always 256 bytes, and a double-density disc's track 0 is single density (below).

## Images

* **Sectors are 256 bytes, always** (**the Guide**: sections 1.3, 2.3 and 9, and Appendix B: "Sector size is 256
  bytes"), numbered from 1; tracks from 0.
* A **raw** image (`.dsk`, as most FLEX emulators write it): every sector in order, track by track, 256 bytes each.
  Logical sector (t, s) is at byte `(t * sectors-per-track + s - 1) * 256`. **Seen**: on all 17 discs the SIR's
  geometry gives exactly the file's size.
* On a double-sided disc FLEX numbers the sectors of both sides as one track. **FLEX** (TSC NEWDISK): side 1's sectors
  carry the IDs that follow side 0's (11-20 on a 10-sector side), so a container's sector IDs are the logical ones.
* **ImageDisk, DSK and TeleDisk** files (series `containers`, 16 Nov 2026): see "In ImageDisk, DSK and TeleDisk files"
  below. None among the samples; read, written and made by the program.
* Sectors are stored in logical order. **The Guide** (9.4): TSC formats a track with its sectors interleaved (5.25":
  physical 1-10 hold logical 1 3 5 7 9 2 4 6 8 10; 8": 1 6 11 3 8 13 5 10 15 2 7 12 4 9 14), so a container that
  keeps physical order (ImageDisk) must be read by sector ID, not by position.

### Track 0 on a double-density disc

**The Guide** (Appendix B, note 1): on a double-density disc track 0 is formatted **single density** "to facilitate
automatic density selection", so it has fewer sectors than the other tracks. The SIR's sectors per track (`$27`) are
the *other* tracks' (the skeletal NEWDISK of Appendix F stores the double-density count there, and ends the directory
at the last sector of the single-density track 0). TSC's formats:

| Disc | Tracks | Sectors per track, tracks 1 on | Track 0 |
| --- | --- | --- | --- |
| 8" single-sided, single density (**TSC's 8" distribution format**) | 77 | 15 | 15 |
| 8" double-sided, single density | 77 | 30 | 30 |
| 8" single-sided, double density | 77 | 26 | 15 |
| 8" double-sided, double density | 77 | 52 | 30 |
| 5.25" single-sided, single density (**TSC's 5.25" distribution format**: 35 tracks) | 35 or 40 | 10 | 10 |
| 5.25" double-sided, single density | 35 or 40 | 20 | 20 |

An image of such a disc holds track 0 in one of two ways, and the program reads both:

* **Padded** to the full track: the file is the SIR's geometry exactly, the directory ends before the end of track 0
  and the sectors after it belong to nothing. **Seen**: EFORTH (35 x 18) has its directory in sectors 5-10 of track 0
  (a single-density track 0 of 10 sectors) and sectors 11-18 in the image belong to nothing. Nothing FLEX writes goes
  to track 0 outside the directory chain, so this needs nothing more.
* **Stored at its own size** (not among the samples): track t > 0 starts at `(T + (t - 1) * sectors-per-track) * 256`,
  T being track 0's sectors, so the file is `(T + last track * sectors-per-track) * 256` bytes. The program takes a
  file to be one when its size is exactly that for some T from 5 to one less than the sectors per track **and**
  sector (0, T) ends track 0's directory (its link is 0/0 or leaves track 0). The second test tells it from a full
  track 0 in a file cut short by the same amount: NEWDISK linked (0, T) to (0, T + 1), and FLEX never changes that
  link. Such a file is opened writable and saved in the same layout.

Other double-density formats keep track 0 double density: **seen** on FHL Color FLEX's FLX505 and FLX503TX (40 x 36,
the directory to 0/36).

### In ImageDisk, DSK and TeleDisk files (series `containers`)

A container records each track as it is on the disc: its sectors' IDs, sizes and order round the track, and (ImageDisk)
its density and data rate. FLEX asks the controller for a sector by its ID, a cylinder's sectors numbered 1 up across
both sides, so the disc is the container's tracks cylinder by cylinder, side 0 then side 1, each side's sectors in ID
order (never in the order they are stored round the track: TSC's interleave, above). A single-density track 0 is a
track of fewer sectors; the program reads the disc as a raw image whose track 0 is stored at its own size (the core's
`Container::setOwnTrack0`, core v1.2.0), so everything above about such images holds: the SIR's geometry must be
exactly the disc, and the directory end at track 0's last sector.

* **Detection** is the raw file's on the container's disc: certain when the SIR's geometry is exactly the disc (a short
  single-density track 0 counted at its own size), possible when it isn't (then read-only). Sector IDs that aren't
  numbered 1, 2, 3 ... on each cylinder (each side from 1, say) are noted in the detection; the disc is still read in
  that order.
* **Changes** are written into the same sectors of the same container: every track keeps its density, sector IDs and
  order, and an ImageDisk file's untouched tracks are written back byte for byte.
* **Save As** a disc in a container: ImageDisk, extended DSK, standard DSK (every track one size: not with a
  single-density track 0) or raw (track 0 at its own size). A raw image is saved as raw only: it doesn't say how its
  sectors lie on the disc. A TeleDisk file is read-only (Save As makes a copy that can be changed).
* **New discs** in ImageDisk or DSK files are the disc TSC's format describes: 10 sectors a side single density (FM)
  and 18 double (MFM) at 250 kbit/s on 5.25" discs, 15 and 26 at 500 kbit/s on 8" discs, side 1 numbered on from side
  0, a double-density disc's track 0 single density with 10 (5.25") or 15 (8") sectors a side, except 40 x 36 (the
  shape of FLX505 and FLX503TX, double density on track 0 too). Sectors in ID order round the track (the core lays out
  no interleave). A raw new disc keeps a short track 0 padded, as before.
* **CPC DSK has no field for FM**: a single-density track 0 reads back as MFM from any DSK file (the data is the same).
* **Checked** against third-party files (`design/test-scripts/containers/check3p.py`): hxcfe (HxC Floppy Emulator)
  ImageDisk and CPC DSK files of FLEX discs through HxC's own FLEX layouts and layouts written for the check, and
  samdisk's extended DSK files; hxcfe 2.14.6.3's faults are listed in `hxc-bugs.md` there.

## Sectors

Every sector of the directory, a file or the free chain: bytes 0-1 the next sector (track, sector), 0/0 at the end;
bytes 2-3 a record number; bytes 4-255 data (252 bytes).

* **FLEX**: a sector taken from the free chain is cleared to zeros, then given its record number; the link is
  written when the next sector is taken. So a file's last sector is padded with zeros and links to 0/0.
* Record numbers: a file's data sectors 1, 2, 3 ...; a random file's two map sectors 0 (**FLEX**, **seen**).

## Track 0

* Sectors 1-2: the boot loader. **FLEX** (TSC NEWDISK) writes its loader into sector 1 only; sector 2 keeps the link
  NEWDISK formatted it with (0/3) and zeros. **Seen** on every sample.
* Sector 3: the **System Information Record** (SIR). `$00-$0F` zero (link 0/0); `$10-$17` volume name and `$18-$1A`
  its "extension" (11 bytes, NUL-padded), `$1B-$1C` volume number, `$1D-$1E` first free sector, `$1F-$20` last free
  sector, `$21-$22` free sector count, `$23-$25` the date the disc was made (month, day, year), `$26` the highest
  track number, `$27` sectors per track (on a double-density disc, the tracks after track 0). **Seen** on all 17
  discs; **FLEX** (NEWDISK, GIMIX FORMAT); **the Guide** (9.1.5) gives the same offsets.
* Sector 4: unused; it keeps NEWDISK's link 0/5 (**seen** on every sample but C009). **Seen**: flexemu's FLEX 9.1
  writes a copy of the SIR there (above, "FLEX 9.1 running"); flexemu's `system.dsk` has one.
* Sectors 5 onwards: the **directory**, a chain of sectors linked as above.

### The volume name

**FLEX**: NEWDISK reads the name as a file specification, so `$10-$17` hold up to 8 characters and `$18-$1A` an
"extension" of up to 3. DISKNAME (on SYS900) shows and changes only the 8 characters, and keeps `$18-$1A`. **Seen**:
`$18-$1A` holds `00 4D 44` (`\0MD`) on 9 samples and `FHL` on EFORTH, a tag left by the formatter, never a name. The
program shows and edits the 8-character name (`$10-$17`) and keeps `$18-$1A` as it is.

DISKNAME also writes today's date into the SIR (`$23-$25`) when it changes the name or number.

## The directory

Each directory sector: 16 bytes of header (the link, the record number, then zeros), then 10 entries of 24 bytes
(**FLEX**: the entry is the FCB's bytes 4-27, read and written whole):

| Bytes | |
| --- | --- |
| 0-7 | name, NUL-padded |
| 8-10 | extension, NUL-padded |
| 11 | attributes: `$80` write-protected, `$40` delete-protected, `$20` read-protected, `$10` catalogue-protected; bits 0-3 kept (**FLEX**, below) |
| 12 | reserved: 0 in a new entry, kept otherwise |
| 13-14 | first sector |
| 15-16 | last sector |
| 17-18 | number of sectors, a random file's map included |
| 19 | random-access flag: 0 sequential; FLEX writes 2 for a random file and tests only non-zero |
| 20 | reserved: 0 in a new entry, kept otherwise |
| 21-23 | date: month, day, year (two digits; years before 70 are read as 20xx; 100 and up as years since 1900, as the BBC Micro's FLEX discs keep them: 117 is 2017) |

* A first byte of 0: a slot never used. A first byte with bit 7 set: a deleted file (**FLEX** writes `$FF` there and
  keeps the rest of the entry).
* **FLEX's search stops at the first never-used slot** (the FMS's name search, and CAT alike): anything after it is
  invisible to FLEX. **Seen**: SY22_411 has two files (`ANALYSIS.CMD`, `CT.CMD`) in its last directory sector after
  160 never-used slots. The program reads every slot of every directory sector, so it lists them.
* Names **seen**: upper-case letters, digits and `-`.

### Attributes (FLEX)

PROT sets `$80` (W), `$40` (D) and `$10` (C), and `X` clears all four, keeping bits 0-3. Nothing in FLEX sets `$20`,
but the FMS honours it. What the FMS refuses:

| Attribute | Refused |
| --- | --- |
| `$80` write-protected | delete (error 11), rename (11), writing a byte into a random file (11) |
| `$40` delete-protected or `$20` read-protected | delete (error 12), rename (12) |
| `$20` read-protected | open for read, when FLEX asks for the check (error 17) |
| `$10` catalogue-protected | nothing; CAT leaves the file out |

## Files

A file is the chain from its first sector to its last, exactly as many sectors as the entry says, the last one
linking to 0/0. Its data is every sector's 252 data bytes in chain order: FLEX keeps no byte count, so the size is
known only to a sector.

A **random-access** file starts with two map sectors, then its data. The program gives a random file's data without
the two map sectors: the map holds sector addresses, which mean nothing anywhere else, and a writer makes a new one.

**FLEX**, the map (`LDC48`-`LDC9D` in the FMS): a list of 3-byte runs (track, sector, count) from byte 4 of the first
map sector, covering the data sectors in order. A run grows while the next data sector is the one after the last
(sector + 1, or sector 1 of the next track after the last sector of a track) and its count is below 255. Runs go at
bytes 4, 7, ... 253 of a map sector (84 runs), then on in the second map sector; a file needing more than 168 runs
can't be written (error 23, "file sector map overflow"). Unused map bytes are zero.

**Text** files end lines with CR and keep runs of spaces as a TAB (`$09`) followed by the number of spaces; the last
sector is padded with NULs. Files are copied out as stored; the viewer expands them.

## How FLEX writes (FLEX)

Settled from the FMS (labels are FHL's, which are TSC FLEX 9.0's addresses). The program does the same.

**The free chain.** The SIR's first free, last free and count are the free list; the FMS keeps them in memory while
it works and writes them back into SIR `$1D-$22` (and nothing else of the SIR) after each change.

* **Taking a sector** (`LD79A`): always the first free sector. The new first free is its link; the count goes down by
  one; when its link is 0/0 the first free, last free and count all become 0. With no free sector the write fails
  (error 7, "all sectors in use").
* **Giving sectors back** (deleting a file, `LDBDB`): the file's whole chain, unchanged, is appended at the **end** of
  the free chain: the last free sector's link is set to the file's first sector, the last free becomes the file's last
  sector, and the count goes up by the file's sector count. On an empty free chain the file's chain becomes it.

**A new file** (open for write, `LD9DD`; close, `LDAC8`):

1. The name must not be in the directory (error 3, "file exists").
2. Its entry goes in the **first free slot the search meets**: the first deleted slot, or the first never-used slot,
   whichever comes first (the search stops at the never-used one).
3. If there is none, the **directory grows** by one sector (`LDA44`): a sector is taken from the free chain as above
   (cleared, record number 1, link 0/0), the last directory sector is linked to it, the SIR is written, and the entry
   goes in its first slot. **Seen**: SYS900's directory has grown twice this way (29/7 and 37/8, record number 1).
4. The entry is written at once: name, attributes 0, both reserved bytes 0, first / last sector 0/0, count 0, the
   random flag 0, and today's date (month, day, year).
5. Data sectors are taken from the free chain one at a time as the data fills them, each linked from the one before,
   numbered 1, 2, 3 ... For a random file the first two sectors taken are its map (record 0), then the data from 1.
6. On close the last sector is written, a random file's last map run is written, then the entry (first and last
   sector, count, random flag 2), then the SIR.
7. **A file with no data is never kept**: closing a file to which nothing was written marks its entry deleted
   (`$FF`). FLEX can't hold an empty file.

**Deleting a file** (`LDBDB`): refused for `$80` (error 11) and `$40` / `$20` (error 12). The chain is given back as
above, then the entry's first byte becomes `$FF` (the rest of the entry, and the file's sectors, are left as they
were), then the SIR is written.

**Renaming a file** (`LDB31`): the new name must not exist (error 3); refused for `$80` (11) and `$40` / `$20` (12).
The entry is rewritten in its own slot with the new name and extension (a new name given without an extension keeps
the old one); nothing else changes, not the date.

**Attributes** (PROT): the entry's byte 11 changes in place; nothing else.

**A new disc** (TSC NEWDISK; GIMIX FORMAT writes the SIR the same way):

* Every sector is formatted with its link set to the next logical sector: (t, s+1), then (t+1, 1) after the last
  sector of a track, and 0/0 after the last sector of the disc. Data and record numbers are zero.
* **The Guide** (9.1.2): NEWDISK then reads every sector; a bad one on track 0 at sector 5 or below stops it, and any
  other is linked out of the free chain and left out of the SIR's count. So a sound disc's free chain may skip
  sectors and hold fewer than (last track) x (sectors per track): Check follows the chain, never the shape.
* The SIR (0/3): link 0/0; the volume name; the number; first free 1/1; last free (last track, sectors per track);
  count (last track) x (sectors per track); today's date; the last track; sectors per track.
* The last sector of track 0 is set to link 0/0, so the directory is 0/5 to the end of track 0, empty. On a
  double-density disc that is the last sector of the single-density track 0 (**the Guide**, Appendix F).
* The boot loader goes into sector 1 (TSC's own code; the program writes none, so its new discs don't boot until
  FLEX's own tools put a loader there).

## Where the program chooses (series flex-2, owner, 15 Nov 2026)

FLEX leaves these to whoever writes the disc, or does something the program can't:

* **An empty host file is refused** ("FLEX can't hold an empty file"): FLEX itself never keeps one.
* **A file copied in keeps its date and its four protection bits**, as FLEX 9's COPY does (it copies byte 11 and the
  date into the new file's FCB); with no date, today's. A random-access file stays random-access, with a new map.
  **Seen**: TSC FLEX 2.0's COPY gives the copy **today's date** instead, and FLEX 9.1's keeps the source's (both run
  in emulators, below); the program follows FLEX 9.
* **Rename takes the name given**, extension and all (FLEX's RENAME keeps the old extension when the new name has
  none; that is the command's, not the disc's). A write-, delete- or read-protected file is not renamed, deleted or
  replaced, as in the FMS; Properties takes the protection off first. The random-access flag can't be changed.
* **The volume name** is the 8 characters at `$10-$17`, stored as typed (printable ASCII; DISKNAME's rule); `$18-$1A`
  and the SIR's date are kept.
* **A new disc** is NEWDISK's layout with no boot loader: sector 1 is all zero (as on D_MAN_1 and DMDR_SC1), so the
  disc works under FLEX but doesn't start it. A loader can be copied from a FLEX disc the user has (sectors 1 and 2 as
  they are), and linked as LINK does (sector 1 bytes 5-6: the file's first sector). A copied loader is linked to the
  disc's `FLEX.SYS` if it has one, else left unlinked (0/0: TSC's FLEX 9 loader then says "DISK NOT LINKED").
* **The shapes of new discs** are those of the samples and TSC's formats (**the Guide**, Appendix B): 35 x 10, 40 x 10,
  35 x 18 (track 0 of 10, as EFORTH), 35 x 20, 40 x 20, 40 x 36 (track 0 of 36, as FLX505), 77 x 15, 77 x 26 (track 0
  of 15), 77 x 30 and 77 x 52 (track 0 of 30). A short track 0 is **padded** to the full track in the image, as
  EFORTH's is, so the file is the SIR's geometry and opens in emulators that take the geometry from the SIR; the
  padding sectors are zero and belong to nothing.
* **Check is stricter than FLEX**: FLEX's search would not see files after a never-used slot, and FLEX would go on
  using a free chain whose count is wrong; the program lists the first and refuses to change a disc with the second.

## What Check reports

Errors (the disc is read-only, and a save is refused): a directory, file or free chain that leaves the disc or loops;
a file chain that doesn't reach its last sector in its count; a random-access file of one sector (its map alone takes
two); a sector in two places (two files, a file and the free
chain, the directory and anything); a free chain that doesn't end at the SIR's last free sector or holds a different
number of sectors than the SIR says; a name twice. Warnings: a file's last sector linking on; a record number out of
order; a random file's map that doesn't list its chain; a date that isn't a date; sectors after track 0 that belong to
nothing (two healthy samples, ABASIC_1 and EFORTH, have them).

**Seen** faults on the samples: C009's free chain loops back to 70/8 after 467 of its 550 sectors; FLX503TX's
`SOLMON.TXT` never reaches its last sector (its first sector is record 1, the second record 1 again); FLEX2-01's free
chain runs past the SIR's last free sector 34/10 into the chain of a 44-sector file no entry names (23/6 to 27/9,
records 1-44), so it holds 61 sectors where the SIR says 17: a file's chain given back to the free chain (as deleting
does) without the SIR being written.

## The disc map and clearing unused space (series map-flex)

The map (Tools > Disc map, `flexdw map`) shows each logical sector as FLEX uses it: track 0's sectors 1 and 2 (the
boot loader) and 4 are system, the SIR (0/3) and the directory chain are the directory, each file's chain is its
file, the free chain is free, and a sector after track 0 that is none of these is lost (in use, no file's). Every
free sector begins with the free chain's link and a record number: those four bytes are the filesystem's, so a free
sector counts as blank when the rest is one byte throughout, and clearing never writes them.

**Deleted files.** Deleting leaves the entry (its first byte `$FF`) and appends the file's chain, unchanged, to the end
of the free chain. Until FLEX takes those sectors for something else the file is still there: the program shows it as
`?` and the rest of its name (FLEX overwrote the first letter) where its chain still runs from its first sector to its
last, in exactly its sector count, through sectors that are all on the free chain. A sector that two deleted entries
both reach is shown for neither. **Seen**: FL2_0SWT holds two such files, FLEX2_B three.

**Clearing** (Tools > Clear unused space, `flexdw wipe`) fills every free sector after its first four bytes with one
byte (E5 unless asked otherwise) and erases deleted entries: FLEX's directory search stops at the first never-used
slot (first byte 0), so a deleted slot **before** the last live entry keeps its `$FF` (the rest zeroed) and one after
it, like a never-used slot holding anything, becomes all zero. FLEX writes a sector whole when it takes it for a file
or the directory, so the fill makes no difference to it. A disc with errors is not cleared.

## Undelete (series undelete)

What FLEX does when it deletes a file, and when it next writes one, settles what can be put back (the facts are those
of **Deleted files** above and of "How FLEX writes"; checked again in FLEX 2.0 under SIMH and FLEX 9.1 under flexemu):

- `DELETE` writes `$FF` over the entry's first byte, leaves the other 23 bytes (the rest of the name, the first and
  last sector, the sector count, the random flag, the date), and appends the file's chain to the end of the free
  chain: the old last free sector's link is set to the file's first sector, the SIR's last free sector becomes the
  file's last, and its free count goes up by the file's sector count. The file's own sectors are not written; its
  last sector's link stays 0/0.
- A new file takes the **first** deleted or never-used directory slot and its sectors from the **head** of the free
  chain. So a deleted file's sectors are taken only once every free sector ahead of them is used, and its entry is
  taken only by a file written while it is the first free slot.

A deleted file can be undeleted when its entry still names a first and last sector, and its chain still runs from the
first to the last in exactly its sector count, through sectors that are all on the free chain, none of them reached
from another deleted entry. The program then does what deleting did, backwards:

- the file's sectors are cut out of the free chain: the free sector before its first (or the SIR's first free sector,
  if it was the head) is linked to the sector after its last; if its last was the SIR's last free sector, that becomes
  the one before (and both are 0/0 when the free chain is left empty); the free count goes down by its sectors;
- its last sector's link is set to 0/0 (FLEX's end of a file);
- the entry's first byte is given back: the name's first character is lost, so the program asks for it (or, in
  `flexdw undelete`, for the whole name with `--as`). The other bytes are left, so a random-access file is one again,
  its sector map as it was.

A file any of whose sectors has been taken (part of another file or the directory, no longer free, or reached from a
second deleted entry) is refused, naming the sector; nothing is half-restored. So is a random-access file of one sector,
which has no room for its map. An entry that names no sectors (FLEX
marks a file it has written nothing to deleted when it closes it) has nothing to restore. The change is staged like
any other: Revert undoes it and Save writes it. **Seen**: FL2_0SWT's two (MESSAGE.TXT, a letter, and OBLIST.TXT's
source) and FLEX2_B's three (FRANK.TXT and its backup FRANK.BAK, and XBASICNG.HLP) all come back whole.

**UniFLEX** has no undelete: see [uniflex-format.md](uniflex-format.md) (`unlink` leaves only the name).

## Not FLEX

Recognised so that the message says what they are, and not opened: **OS-9** (an RBF identification sector in sector
0: the sector count, sectors per track, the allocation map's size matching the count, the root directory inside the
disc) and **UniFLEX** (the SIR in 512-byte block 1 naming the file system at byte 26 and the pack at byte 40). Both
**seen** among the samples (C022, C022_1; C012_1, C014).
