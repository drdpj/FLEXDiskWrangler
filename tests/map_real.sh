#!/bin/bash
# FLEX Disk Wrangler - Copyright (C) 2026 Daniel Jameson - GPL v3 or later
# map_real.sh <flexdw> <work dir> <image>... : the disc map and Clear unused space on every disc given (series
# map-flex). For each FLEX or UniFLEX disc in a raw image: `flexdw map --json` against the independent reader
# (flex_check.py map, uniflex_check.py map: every sector's kind, owner and number); then, on copies, `flexdw wipe`
# (E5) and `flexdw wipe --keep-deleted --fill=00`, each against the independent check of what clearing may change
# (flex_check.py wipe, uniflex_check.py wipe: only free space and deleted entries, the files the same, no new errors);
# every file `flexdw get` gives the same before and after; the map afterwards with no old data and no deleted file in
# free space. A disc with errors is read-only: its map is checked and the wipe must be refused. The images given are
# never changed. Two sample discs must show their deleted files: FL2_0SWT two and FLEX2_B three (the plan's
# discmap.md). Ends "map_real: N discs ..." and exits 1 on any FAIL line.
tool=$1; work=$2; shift 2
here=$(cd "$(dirname "$0")" && pwd)
fail=0; n=0; flex=0; uf=0; cleared=0; refused=0; skipped=0
declare -A want_deleted=([FL2_0SWT.DSK]=2 [FLEX2_B.DSK]=3)
rm -rf "$work"; mkdir -p "$work"
for img in "$@"; do
  t="$work/$n"; mkdir -p "$t"; n=$((n + 1))
  name=$(basename "$img")
  fs=$("$tool" info "$img" --json 2>/dev/null | python3 -I -c "import json, sys; r = json.load(sys.stdin).get('result') or {}; print((r.get('chosen') or {}).get('fsId', ''))" 2>/dev/null)
  case $fs in
    flex) chk="$here/flex_check.py" ;;
    uniflex) chk="$here/uniflex_check.py" ;;
    *) echo "$name: not FLEX or UniFLEX, skipped"; skipped=$((skipped + 1)); continue ;;
  esac
  # named but not opened (a UniFLEX SIR describing no file system): nothing to map
  "$tool" ls "$img" > /dev/null 2>&1 || { echo "$name: not opened, skipped"; skipped=$((skipped + 1)); continue; }
  [ "$fs" = flex ] && flex=$((flex + 1)) || uf=$((uf + 1))
  cp "$img" "$t/before"; cp "$img" "$t/after"; cp "$img" "$t/kept"
  timeout 120 "$tool" map "$t/before" --tracks --json > "$t/map.json" || { echo "FAIL $name: map"; fail=1; continue; }
  timeout 600 python3 -I "$chk" map "$t/before" "$t/map.json" > "$t/c1"; r=$?
  [ $r = 0 ] || { echo "FAIL $name: $(head -6 "$t/c1")"; fail=1; continue; }
  said="map: $(cut -d' ' -f2- "$t/c1")"
  if [ -n "${want_deleted[$name]}" ] && ! grep -q " ${want_deleted[$name]} deleted files$" "$t/c1"; then
    echo "FAIL $name: ${want_deleted[$name]} deleted files must be on the map: $(cat "$t/c1")"; fail=1; continue
  fi
  if "$tool" check "$t/before" > /dev/null 2>&1; then
    timeout 120 "$tool" wipe "$t/after" --json > "$t/wipe.json" || { echo "FAIL $name: wipe: $(head -c 300 "$t/wipe.json")"; fail=1; continue; }
    timeout 120 "$tool" wipe "$t/kept" --keep-deleted --fill=00 > /dev/null || { echo "FAIL $name: wipe --keep-deleted"; fail=1; continue; }
    timeout 600 python3 -I "$chk" wipe "$t/before" "$t/after" "$t/map.json" E5 > "$t/c2" || { echo "FAIL $name: wipe: $(head -6 "$t/c2")"; fail=1; continue; }
    timeout 600 python3 -I "$chk" wipe "$t/before" "$t/kept" "$t/map.json" 00 --keep-deleted > "$t/c3" || { echo "FAIL $name: wipe --keep-deleted: $(head -6 "$t/c3")"; fail=1; continue; }
    "$tool" check "$t/after" > /dev/null 2>&1 || { echo "FAIL $name: check fails after clearing"; fail=1; continue; }
    mkdir -p "$t/g1" "$t/g2"
    "$tool" get "$t/before" / "$t/g1" > /dev/null 2>&1; "$tool" get "$t/after" / "$t/g2" > /dev/null 2>&1
    diff -r "$t/g1" "$t/g2" > /dev/null || { echo "FAIL $name: flexdw gets other files after clearing"; fail=1; continue; }
    "$tool" map "$t/after" --tracks --json > "$t/map2.json"
    left=$(python3 -I -c "import json, sys; r = json.load(open(sys.argv[1]))['result']; print(sum(t['use'].count('o') + t['use'].count('x') for t in r['tracks']))" "$t/map2.json")
    [ "$left" = 0 ] || { echo "FAIL $name: $left sectors still old data or a deleted file's after clearing"; fail=1; continue; }
    again=$("$tool" wipe "$t/after" --json | python3 -I -c "import json, sys; r = json.load(sys.stdin)['result']; print(r['sectors'] + r['entries'])")
    [ "$again" = 0 ] || { echo "FAIL $name: a second clearing still changes $again sectors or entries"; fail=1; continue; }
    said="$said; cleared: $(cut -d' ' -f2- "$t/c2"); kept: $(cut -d' ' -f2- "$t/c3")"
    cleared=$((cleared + 1))
  else
    if "$tool" wipe "$t/after" > /dev/null 2>&1 || ! cmp -s "$img" "$t/after"; then echo "FAIL $name: a disc with errors was cleared"; fail=1; continue; fi
    said="$said; has errors: clearing refused"
    refused=$((refused + 1))
  fi
  echo "$name ($fs): $said"
done
echo "map_real: $n discs ($flex FLEX, $uf UniFLEX, $skipped neither or not opened): every map as the independent readers read it; $cleared cleared and checked, $refused with errors refused"
exit $fail
