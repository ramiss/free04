#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# free04 start, run by DJI's upgrade_test hook, which deletes its saved command first. The next start
# is queued again at once, but state/phase makes sure that a start which failed or lost power is followed by a stock one.
WHO=boot
. /data/free04/common.sh || exit 1

# --- gates: leave stock running, change nothing ---
[ -f $S/enabled ] || { log "switched off"; exit 0; }
[ -f $S/update ] && exec /system/bin/sh $B/update.sh
have=$(getprop ro.dji.build.version); want=$(cat $S/build)
[ -n "$have" ] && [ "$have" = "$want" ] || { log "firmware '$have', installed for '$want'"; exit 0; }
bm=$(bootmode)
[ $(num $S/fails 0) -lt $MAXFAIL ] || { log "$(num $S/fails 0) failed starts: paused"; exit 0; }

# --- quiet: nothing is touched but our own files and the hook, so losing power here says nothing about free04 ---
hold 1; judge || exit 0
if [ "$bm" != 0 ]; then
    [ "$bm" = 1 ] && requeue_charger       # also the "next power-on only": nothing was started, so it is not used up
    unplant; log "bootmode '$bm' is not a normal boot"; exit 0
fi
if [ "$(cat $S/phase 2>/dev/null)" = rest ]; then
    hold 30; put $S/phase done; log "the last start lost power half way: this one stays stock, the next one is normal"; exit 0
fi
put $S/phase quiet

# Started from here, the mods could not read the radio's state, and the link mod would stay silent. So DJI's
# service is asked to start them (f4kick.c). Exactly one start: whoever moves the file run/kick away does it.
kick() {    # 0 = the mods were started
    K=${F4_BIN:-/dev/socket/free04}.kick; new=$B/v/$(cat $B/current)/f4kick; rm -rf $K
    [ -f $new ] && mkdir -m 700 $K && cp $new $K/f4kick && chmod 700 $K/f4kick || return 1
    rm -f $B/run/kicked; echo 1 > $B/run/kick
    said=$($K/f4kick "setsid /system/bin/sh $B/mods.sh kicked </dev/null >/dev/null 2>&1 &" 2>&1); rc=$?; rm -rf $K
    log "asked DJI's service to start the mods: $said ($rc)"
    k=0; while [ $rc = 0 ] && [ -f $B/run/kick ] && [ $k -lt 10 ]; do k=$((k + 1)); sleep 1; done
    mv -f $B/run/kick $B/run/kicked 2>/dev/null || return 0
    log "it did not"; return 1
}

log "DJI's start test ran us"
hold 25; i=0; until usb_ready; do i=$((i + 1)); [ $i -gt 300 ] && { put $S/phase done; unplant; log "stock USB never became ready"; exit 1; }; [ -f $S/enabled ] || { unplant; exit 0; }; ours || plant quiet; sleep 0.2; done

# --- from here on a start that ends early is judged by the next one. If that can't be noted safely, nothing is started ---
[ -f $S/bootstart ] || unplant          # "next power-on only" is used up now
put $S/phase risk; [ "$(cat $S/phase 2>/dev/null)" = risk ] || { unplant; log "cannot write the state: nothing started"; exit 1; }
failed() { put $S/fails $(($(num $S/fails 0) + 1)); put $S/phase done; unplant; exit 1; }
# A release that was healthy at its last start needn't wait for ADB (over 30 s). A new release, or one whose last
# start failed or lost power, comes last, below.
early=
if [ -f $S/mods_on ] && [ ! -f $S/trial ] && [ "$(num $S/modfails 0)" = 0 ] && [ "$(num $S/cuts 0)$(num $S/modcuts 0)" = 00 ] && [ -f $S/enabled ] && [ ! -f $S/fault ] &&
   [ "$(getprop dji.prop.external_version)" = "$(cat $S/external)" ]; then log "starting the mods early"; kick & early=$!; fi
sleep 5
[ "$(getprop dji.prop.external_version)" = "$(cat $S/external)" ] || { put $S/phase done; unplant; log "external version changed"; exit 0; }
[ -f $S/enabled ] || { put $S/phase done; unplant; log "switched off while waiting"; exit 0; }
[ "$(cat $S/fault 2>/dev/null)" = hang ] && { log "TEST FAULT: hang"; sleep 100000; }
adb_on || failed
log "root ADB healthy"
put $S/fails 0; put $S/cuts 0; put $S/phase done

if [ -f $S/bootstart ] && [ -f $S/enabled ]; then
    plant || exit 1
    sleep 5                     # DJI's reader cleans up when it exits: make sure ours is still there
    if ours; then log "queued for the next boot"; else log "the hook changed after queueing: next boot is stock"; fi
else log "one boot only: not queueing"; fi

# Mods come last and have their own failure count: a bad mod can't cost you root ADB.
[ -f $S/mods_on ] || exit 0
[ -f $S/modskip ] && { rm -f $S/modskip; sync; log "two starts lost power before the mods were proven: this one goes without mods"; exit 0; }
[ -n "$early" ] && wait $early && exit 0
kick && exit 0
log "starting the mods here, the link will stay silent"
exec /system/bin/sh $B/mods.sh
exit 0
