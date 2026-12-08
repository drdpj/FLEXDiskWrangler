#!/bin/bash
# FLEX Disk Wrangler - Copyright (C) 2026 Daniel Jameson - GPL v3 or later
# undelete_real.sh <flexdw> <work dir> <discs>... : undelete (series undelete) on real and synthetic discs.
# Every FLEX disc given: `flexdw ls --deleted --json` must list what the independent reader (flex_check.py deleted)
# lists, each restorable or not alike. On a copy of each disc that checks clean, every deleted file that can be
# undeleted is restored in turn (the lost first letter as the disc's own text says it was where it is known, else X),
# each step checked byte for byte by flex_check.py undelete (its model: the chain cut out of the free chain, the SIR
# after it), flexdw check and the independent reader clean after. The sample discs' deleted files hold what is known
# of them: FL2_0SWT's two (MESSAGE.TXT, a letter from Frank Hogg naming OBLIST.TXT, and OBLIST.TXT's source) and
# FLEX2_B's three (FRANK.TXT and its backup FRANK.BAK, letters that begin alike, and XBASICNG.HLP, which says the copy
# of XBASIC is no good). UniFLEX discs: listed, none restorable. Ends "undelete_real: ..." and exits 1 on any FAIL line.
tool=$1; work=$2; shift 2
here=$(cd "$(dirname "$0")" && pwd)
fail=0; n=0; restored=0; uf=0
rm -rf "$work"; mkdir -p "$work"
for img in "$@"; do
  name=$(basename "$img"); t="$work/$n"; mkdir -p "$t"; n=$((n + 1))
  "$tool" ls "$img" --deleted --json > "$t/ls.json" 2>/dev/null || { echo "$name: doesn't open, skipped"; continue; }
  fs=$(python3 -I -c "import json, sys; r = json.load(open(sys.argv[1]))['result']; print(r.get('fs') or '')" "$t/ls.json" 2>/dev/null)
  python3 -I -c "
import json, sys
for e in json.load(open(sys.argv[1]))['result']['entries']: print(e['name'], 'yes' if e['restorable'] else 'no')" "$t/ls.json" > "$t/got"
  if grep -q "^/" "$t/got" || "$tool" info "$img" --json 2>/dev/null | grep -q '"uniflex"'; then
    grep -q " yes$" "$t/got" && { echo "FAIL $name (UniFLEX): a removed file offered: $(grep ' yes$' "$t/got" | head -2)"; fail=1; continue; }
    uf=$((uf + 1)); continue
  fi
  python3 -I "$here/flex_check.py" deleted "$img" > "$t/want" 2>/dev/null
  cmp -s "$t/got" "$t/want" || { echo "FAIL $name: ls --deleted: $(tr '\n' ' ' < "$t/got"); flex_check.py: $(tr '\n' ' ' < "$t/want")"; fail=1; continue; }
  "$tool" check "$img" > /dev/null 2>&1 || { [ -s "$t/got" ] && echo "$name: listed as flex_check.py lists them ($(wc -l < "$t/got")); not undeleted (the disc has errors)"; continue; }
  grep -q " yes$" "$t/got" || continue
  cp "$img" "$t/d.dsk"; ok=1; k=0
  while read -r del yes; do
    [ "$yes" = yes ] || continue
    case "$name:$del" in
      FL2_0SWT.DSK:?BLIST.TXT) new=OBLIST.TXT ;; FLEX2_B.DSK:?BASICNG.HLP) new=XBASICNG.HLP ;; *:?RANK.*) new=F${del#?} ;;
      *:?ESSAGE.TXT) new=MESSAGE.TXT ;; *) new=X${del#?} ;;
    esac
    cp "$t/d.dsk" "$t/before.dsk"
    "$tool" undelete "$t/d.dsk" "$del" --as="$new" > "$t/out" 2>&1 || { echo "FAIL $name: undelete $del: $(cat "$t/out")"; ok=0; break; }
    python3 -I "$here/flex_check.py" undelete "$t/before.dsk" "$t/d.dsk" "$del" "$new" > "$t/chk" || { echo "FAIL $name: $del: $(head -3 "$t/chk")"; ok=0; break; }
    "$tool" check "$t/d.dsk" > "$t/check" 2>&1 || { echo "FAIL $name: check after undeleting $del: $(head -3 "$t/check")"; ok=0; break; }
    k=$((k + 1))
  done < "$t/got"
  [ $ok = 1 ] || { fail=1; continue; }
  restored=$((restored + k))
  # what is known of the sample discs' deleted files
  rm -rf "$t/out.d"; "$tool" get "$t/d.dsk" / "$t/out.d" > /dev/null 2>&1
  has() { grep -q "$2" "$t/out.d/$1" 2>/dev/null || { echo "FAIL $name: the restored $1 doesn't hold \"$2\""; fail=1; }; }
  case $name in
    FL2_0SWT.DSK) [ $k = 2 ] || { echo "FAIL $name: $k undeleted, not 2"; fail=1; }
                  has message.txt "FROM FRANK HOGG"; has message.txt "OBLIST.TXT"; has oblist.txt "NAM OBLIST" ;;
    FLEX2_B.DSK)  [ $k = 3 ] || { echo "FAIL $name: $k undeleted, not 3"; fail=1; }
                  has frank.txt "HI AGAIN..THE KIDS DID NOT MAIL THE PACKAGE"; has frank.bak "HI AGAIN..THE KIDS DID NOT MAIL THE PACKAGE"
                  has xbasicng.hlp "I WAS ABLE TO COPY XBASIC BUT THE ONE I HAVE IS BAD" ;;
  esac
  echo "$name: $k undeleted ($(grep ' yes$' "$t/got" | cut -d' ' -f1 | tr '\n' ' ')), each as flex_check.py's model has it; the disc checks clean"
done
echo "undelete_real: $n discs, $restored files undeleted, $uf UniFLEX discs (nothing offered)"
exit $fail
