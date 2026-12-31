#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# race_test.sh <folder with f4linkd (-DSIM), linkpeer>: Race Mode, by counting every message that leaves the O4
set -u; X=$1; fail=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
A=$(mktemp -d); trap 'kill $(jobs -p) 2>/dev/null; rm -rf $A' EXIT
unit() { export F4_ROOT=$A/$1 F4_LINK=$A.$1 F4_SIM=$A/$1/sim; mkdir -p $F4_ROOT/run/outbox $F4_ROOT/state; [ "${2:-}" ] && echo "host=1c00 set=1 id=2" > $F4_ROOT/state/link.conf; $X/f4linkd > $F4_ROOT/log 2>&1 & }
cap() { { head -c 443 /dev/zero; printf "\\000\\001\\002\\$(printf %03o $(($1 & 255)))\\$(printf %03o $(($1 >> 8 & 255)))\\$(printf %03o $(($1 >> 16)))"; head -c 33 /dev/zero; printf "\\$(printf %03o ${2:-1})"; head -c 20 /dev/zero; } > $A/shm.n; cat $A/shm.n > ${3:-$A/shm}; }
race() { export F4_SHM=$A/r$1.shm F4_COUNT=$A/$1.n; : > $F4_COUNT; cap 9600 0 $F4_SHM; unit $1 on; sleep .3; F4_SHARE=$2 $X/linkpeer 0 > $A/$1/peer & sleep 1.5; }
count() { stat -c %s $A/$1.n; }
race r1 3; a0=$(count r1); cap 9600 1 $F4_SHM; sleep 2.5; a1=$(count r1); cap 9600 2 $F4_SHM; sleep .3; a2=$(count r1); $X/linkpeer urgent 9 no > $A/r1/s; sleep 2.5; a3=$(count r1); cap 9600 1 $F4_SHM; sleep 2.5; a4=$(count r1); : > $F4_SHM; sleep .3; a5=$(count r1); sleep 1.2; a6=$(count r1)
ok "nothing is sent before the goggles tell the mode ($a0)" '[ $a0 = 0 ] && [ $a1 -gt 5 ]'
ok "Race Mode: not one message, and it goes on afterwards ($a2 $a3 $a4)" '[ $a3 = $a2 ] && grep -q "result 0" $A/r1/s && [ $a4 -gt $((a3 + 5)) ] && grep -q "Race Mode: silent" $A/r1/log'
ok "mode unreadable: silent" '[ $a5 = $a6 ]'
race r2 3,race=1; cap 9600 1 $F4_SHM; sleep 2; cap 9600 2 $F4_SHM; sleep .5; b1=$(count r2); sleep 1.5; b2=$(count r2)
ok "Race Mode with the user's consent, which is kept ($b1 $b2)" '[ $b2 -gt $((b1 + 3)) ] && [ -e $A/r2/state/race_ok ]'
unset F4_COUNT; [ $fail = 0 ] || tail -n 12 $A/r1/log $A/r2/log
exit $fail
