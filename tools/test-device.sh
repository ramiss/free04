#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Builds and runs the device tests, all at once, on a normal Linux with gcc (from the project root).
# CUTS=0 leaves out the starts that lose power (sys_test.sh cuts): they load the computer and disturb timing tests beside them.
cd "$(dirname "$0")/.."; o=$(mktemp -d); trap 'rm -rf $o' EXIT
W="-std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation -Idevice/sdk"
proto() { gcc $W -O1 -g -fsanitize=address,undefined device/test/f4proto_test.c device/sdk/f4proto.c -o $o/proto && $o/proto; }
budget() { gcc $W -O1 -g -fsanitize=address,undefined device/test/budget_test.c -o $o/budget && $o/budget; }
gyro() { gcc $W -O1 -g -fsanitize=address,undefined device/test/gyro_test.c -o $o/gyro -lm && $o/gyro; }
f4d() { gcc $W -O2 -DHEALTH_S=2 -DCRASH_WINDOW_S=12 device/f4d/f4d.c -o $o/f4d && bash device/test/f4d_test.sh $o/f4d; }
sys() { bash device/test/sys_test.sh; }
cuts() { [ "$CUTS" = 0 ] && return 0; bash device/test/sys_test.sh cuts 2>&1 | grep -v Killed; return ${PIPESTATUS[0]}; }
programs() { S="device/sdk/f4proto.c device/sdk/f4peer.c -lpthread"; gcc $W -O2 -DSIM mods/link/src/f4linkd.c $S -o $o/f4linkd && gcc $W -O2 device/test/linkpeer.c $S -o $o/linkpeer && gcc $W -O2 mods/recname/src/recname.c -o $o/recname && gcc $W -O2 mods/au_stats/src/au_stats.c -o $o/au_stats && gcc $W -O2 mods/au_gyro/src/au_gyro.c -o $o/au_gyro -lm; }
link() { bash device/test/link_test.sh $o; }
race() { bash device/test/race_test.sh $o; }
limit() { bash device/test/limit_test.sh $o; }
speed() { bash device/test/speed_test.sh $o; }
programs > $o/programs.log 2>&1 || { cat $o/programs.log; exit 1; }
for t in proto budget gyro f4d sys cuts link race limit speed; do $t > $o/$t.log 2>&1 & p="$p $!"; done
bad=0; for j in $p; do wait $j || bad=1; done; tail -n 60 $o/*.log; grep -h "^FAIL" $o/*.log; exit $bad
