#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# For tools/hw/run.mjs: runs one test program from RAM, in dji_services, with the mods stopped before by the caller.
B=/data/free04; mkdir $B/run/seen.$1 2>/dev/null || exit 0
O=$B/run/ctl.$1; shift; X=/dev/socket/free04-test
if [ "$1" = live ]; then     # goes on after USB is unplugged; the answer is in log/hw.log
    { rm -rf $X; mkdir -m 700 $X && cp ${0%/*}/imutest $X/ && chmod 700 $X/imutest || exit 1; } 2>/dev/null
    (setsid $X/imutest "$@" </dev/null >$B/log/hw.log 2>&1 &); sleep 2; { cat $B/log/hw.log; echo "rc=0"; } > $O.new; mv $O.new $O; exit 0
fi
{ rm -rf $X; mkdir -m 700 $X && cp ${0%/*}/imutest $X/ && chmod 700 $X/imutest && timeout 40 $X/imutest "$@"; r=$?; rm -rf $X; echo "rc=$r"; } > $O.new 2>&1; mv $O.new $O
