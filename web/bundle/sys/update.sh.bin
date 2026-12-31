#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Update mode: carries root across a DJI firmware update. Old firmware: keep the hook queued, touch
# nothing else. New firmware: wait until no firmware partition was written for 120 s, record what
# changed, leave the hook, then root ADB for that boot only.
WHO=update
. /data/free04/common.sh || exit 1
QUIET=$(num $S/t_quiet 120); MINUP=$(num $S/t_minup 180); MAXWAIT=1200; MAXBOOTS=12
writes() { grep -E ' mmcblk0p(6|7|8|9|10|11|15|16|17|18) ' /proc/diskstats 2>/dev/null | while read -r a b n r1 r2 r3 r4 w1 w2 ws rest; do echo -n "$n=$ws "; done; }

old=$(cat $S/build); have=$(getprop ro.dji.build.version); bm=$(bootmode)
c=$(($(num $S/boots 0) + 1)); put $S/boots $c
log "boot $c, firmware '$have' (was '$old'), bootmode '$bm'"
[ $c -le $MAXBOOTS ] || { log "$c boots: giving up, not queueing"; exit 0; }
[ "$bm" = 0 ] || requeue_charger
sleep 12                        # DJI's reader deletes the hook files again when it exits
plant && log "queued for the next boot"
if [ -z "$have" ] || [ "$have" = "$old" ]; then log "old firmware: nothing else to do"; exit 0; fi

nb=$(($(num $S/newboots 0) + 1)); put $S/newboots $nb
last=$(writes); [ -n "$last" ] || { log "cannot see partition writes: leaving USB alone"; exit 0; }
t=$(sec); while :; do
    sleep 5; now=$(writes); s=$(sec)
    [ "$now" = "$last" ] || { last=$now; t=$s; }
    [ $((s - t)) -ge $QUIET ] && [ "$s" -ge $MINUP ] && break
    [ "$s" -ge $MAXWAIT ] && { log "firmware is still being written: leaving USB alone"; exit 0; }
done
v1=$(sha256sum < /dev/block/mmcblk0p17); v2=$(sha256sum < /dev/block/mmcblk0p18)
{ echo "boot $c new $nb uptime $(sec)"; echo "external $(getprop dji.prop.external_version) build $have"; echo "vendor1 $v1"; echo "vendor2 $v2"
  for f in /system/bin/upgrade_test /system/bin/start_upgrade_test.sh /system/bin/product_config.sh /system/lib64/libupgrade_common.so /system/bin/setup_usb.sh /vendor/etc/selinux/precompiled_sepolicy; do sha256sum $f; done; } > $B/log/update.txt 2>&1; sync
log "no firmware writes for $QUIET s; recorded in update.txt"
if [ "$v1" != "$v2" ] && [ $nb -lt 2 ]; then log "the two slots differ: leaving USB alone until the next boot"; exit 0; fi
usb_ready || { log "stock USB is not ready: leaving it alone"; exit 0; }
unplant || { log "could not clear the hook: leaving USB alone"; exit 1; }   # out of the hook BEFORE touching USB
adb_on && log "root ADB healthy, this boot only"
