#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# For run.mjs: runs iccmem from RAM in dji_services. The queue's address comes from the kernel log of this start.
B=/data/free04; mkdir $B/run/seen.$1 2>/dev/null || exit 0
O=$B/run/ctl.$1; shift; X=/dev/socket/free04-mem; a=$1; shift
{ q=$(grep -h 'channel mcu0-ap0-3.0, channel config' /blackbox/system/kmsg.log | tail -1); q=$(echo "${q##*/}" | cut -c1-8); echo "queue from the kernel log: $q"
rm -rf $X; mkdir -m 700 $X && cp ${0%/*}/iccmem $X/ && chmod 700 $X/iccmem; if [ $a = rec ]; then f=$(ls -t /blackbox/flight*/flyctrl/FLY-*.DAT | head -1); echo "log $f"; set -- $1 $B/log/mem.bin $f; fi; [ $a = now ] && set -- $1 $B/log/mem.bin
if [ $a = live ]; then (setsid $X/iccmem live $q $1 $B/log/mem.bin </dev/null >$B/log/hw.log 2>&1 &); sleep 1; cat $B/log/hw.log; echo "rc=0"; else timeout 32 $X/iccmem $a $q "$@"; r=$?; rm -rf $X; echo "rc=$r"; fi; } > $O.new 2>&1; mv $O.new $O
