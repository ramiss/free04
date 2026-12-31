#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Bench test: the camera program once with gyrotap beside DJI's own add-on library, until it ends or the unit restarts.
# Run in dji_services by run.mjs. Nothing of this is there after a restart.
# BLOCKED since 30 Dec 2026: SELinux refuses this start, and DJI's camera then crashes until the unit restarts. See docs/hardware-log.md.
[ "$1" = camera ] || { mkdir -p /data/free04/run; echo "blocked, see docs/hardware-log.md" > /data/free04/run/ctl.$1; exit 0; }; exit 1
B=/data/free04; X=/dev/socket/free04-gyro; L=$B/log/gyro.log
if [ "$1" != camera ]; then
    mkdir $B/run/seen.$1 2>/dev/null || exit 0
    O=$B/run/ctl.$1; T=${0%/*}; {
    if [ -e $X ]; then echo "already used since the last restart"; r=1
    elif [ "$(getprop init.svc.dji_camera3)" != running ]; then echo "the camera program does not run"; r=1
    else r=0; mkdir -m 700 $X && cp $T/libgyrotap.so $T/tapread $X/ && cp $0 $X/start.sh && chmod 700 $X/* && head -c 548928 /dev/zero > $X/ring && chmod 600 $X/ring || r=1
        [ $r = 0 ] && { (setsid /system/bin/sh $X/start.sh camera </dev/null >$L 2>&1 &); sleep 22; cat $L; }
    fi; echo "rc=$r"; } > $O.new 2>&1; mv $O.new $O; exit 0
fi
say() { echo "$(date +%H:%M:%S) $*"; }
stock() { say "$1: DJI's own start"; setprop dji.camera_service 1; exit 0; }
C=/squashfs/img/system
[ -x $C/bin/dji_camera3 ] || { say "no $C/bin/dji_camera3: nothing done"; exit 0; }
say "stopping the camera program"; setprop dji.camera_service 0
i=0; while pidof dji_camera3 >/dev/null; do i=$((i + 1)); [ $i -gt 20 ] && stock "it does not stop"; sleep 0.5; done
say "stopped"; ulimit -c 0
env -i PATH=$PATH LD_LIBRARY_PATH=$C/lib64:$C/lib64 LD_PRELOAD=libdcam_hook.so:$X/libgyrotap.so $C/bin/dji_camera3 -d cs -m coroutine -g -r "system_mem_debug_dump_path=/blackbox/camera/log/cam_malloc_debug.txt;" >/dev/null 2>&1 &
P=$!; say "started with the copy library, pid $P"; $X/tapread $X/ring 1800 &
n=0; while kill -0 $P 2>/dev/null; do
    sleep 1; n=$((n + 1)); [ $n = 8 ] && say "runs for 8 s, library in place: $(grep -c gyrotap /proc/$P/maps)"
    [ "$(getprop init.svc.dji_camera3)" = running ] && { say "DJI starts its own: ending ours"; kill $P; sleep 1; kill -9 $P 2>/dev/null; exit 0; }
done
wait $P; stock "ended with $?"
