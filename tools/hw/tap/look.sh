#!/system/bin/sh
# only reads: how the camera program runs
B=/data/free04; mkdir $B/run/seen.$1 2>/dev/null || exit 0
O=$B/run/ctl.$1
{ P=$(pidof dji_camera3); echo "me $(cat /proc/self/attr/current) camera $P $(cat /proc/$P/attr/current)"
grep squashfs /proc/mounts; ls -Z /squashfs/img/system/bin/dji_camera3; ls -ld /squashfs/img/system
for p in $P self; do echo "== $p oom $(cat /proc/$p/oom_score_adj) $(grep -E 'CapEff|Seccomp|Uid|Groups' /proc/$p/status | tr '\t\n' '  ')"; cat /proc/$p/cgroup; sed -n '2,$p' /proc/$p/limits | tr -s ' '; done
echo "== env"; tr '\0' '\n' < /proc/$P/environ; echo "== my env"; env; getprop init.svc.dji_camera3; getprop dji.camera_service; umask; free -m | head -3; df /dev/socket | tail -1
echo rc=0; } > $O.new 2>&1; mv $O.new $O
