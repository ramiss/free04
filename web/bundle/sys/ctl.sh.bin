#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Every change of the unit's state goes through here, run in dji_services (the ADB shell may not
# write the hook). Usage: ctl.sh <nonce> <command> [args]; the answer is run/ctl.<nonce>, last line
# "rc=<n>".
WHO=ctl
B=/data/free04; NONCE=$1; shift
case "$NONCE" in ''|*[!a-z0-9]*) exit 2;; esac
mkdir -p $B/run $B/log $B/state $B/v
mkdir $B/run/seen.$NONCE 2>/dev/null || exit 0      # the same request again: DJI's handler can run a line twice
D=${0%/*}; . $D/common.sh || exit 1
OUT=$B/run/ctl.$NONCE
die() { echo "$*"; exit 1; }

known() {   # is this exact unit and firmware in the list that came with the release?
    grep -qxF "$(getprop ro.product.device) $(getprop dji.prop.external_version) $(getprop ro.dji.build.version)" $1
}
foreign() { [ -e "$BLK" ] && ! cmp -s $BLK $B/hookcmd; }
X=${F4_BIN:-/dev/socket/free04}
# After a power cut f4d.pid is still there, and its number may belong to any other program by now. $X is RAM:
# without it no mods were started since power-on. A process that may not be looked into counts as ours.
mods_run() {
    mp=$(cat $B/run/f4d.pid 2>/dev/null); [ -n "$mp" ] && [ -f $X/f4d ] && [ -d /proc/$mp ] || return 1
    mc=$(tr '\0' ' ' 2>/dev/null < /proc/$mp/cmdline) || return 0
    case "$mc" in *f4d*) return 0;; esac; return 1
}
stop_mods() {
    mods_run || { rm -f $B/run/f4d.pid $B/run/stop; return 0; }
    echo stop > $B/run/stop; i=0
    while mods_run; do i=$((i + 1)); [ $i -gt 20 ] && return 1; sleep 1; done
    rm -f $B/run/f4d.pid $B/run/stop
}
start_mods() {      # USB power only: no camera, no radio, so nothing to run and nothing that could prove healthy
    [ "$(bootmode)" = 1 ] && return 0
    (setsid /system/bin/sh $B/mods.sh </dev/null >/dev/null 2>&1 &)
}
core() { grep -qx core=1 "$B/v/$(cat $B/current)/mods/$1/mod.conf"; }
good_name() { case "$1" in ''|.*|*[!A-Za-z0-9._-]*) return 1;; esac; }

commit() {  # stage -> a new release directory; the old one stays as `previous`
    st=$B/stage; rel=$1
    good_name "$rel" || die "bad release name"
    [ -f /data/o4mod/enabled ] && die "o4mod is still on: run 'o4mod.py uninstall' first"
    known $st/sys/known || die "unknown unit or firmware: $(getprop ro.product.device) $(getprop dji.prop.external_version) $(getprop ro.dji.build.version)"
    foreign && die "DJI has its own command queued: power-cycle once, then try again"
    [ "$(df -k /data | tail -1 | tr -s ' ' | cut -d' ' -f4)" -gt 8192 ] || die "less than 8 MB free on /data"
    # exactly the files of the manifest, with the right content
    [ -z "$(find $st ! -type f ! -type d)" ] || die "the upload holds something other than files"
    want=$(wc -l < $st/manifest); got=$(find $st -type f | wc -l)
    [ "$want" -gt 0 ] && [ "$got" -eq $((want + 1)) ] || die "the upload has $got files, expected $((want + 1))"
    while read -r sum path; do
        case "$path" in /*|*..*) die "bad path $path";; esac
        [ "$(sha256sum < $st/$path | cut -d' ' -f1)" = "$sum" ] || die "$path arrived damaged"
    done < $st/manifest || exit 1
    for f in $st/sys/*.sh; do /system/bin/sh -n $f || die "$f does not parse"; done
    # from here on: no reader ever sees a half-written release
    stop_mods || die "the running mods do not stop: restart the unit first"
    unplant || die "could not clear the hook"
    find $st -type d | while read -r d; do chmod 700 "$d"; done; find $st -type f | while read -r f; do chmod 600 "$f"; done
    chmod 700 $st/f4d $st/f4kick $st/mods/*/bin/* 2>/dev/null; chown -R 0:0 $st
    rm -rf $B/v/$rel.old; [ -d $B/v/$rel ] && mv $B/v/$rel $B/v/$rel.old
    mv $st $B/v/$rel && sync || die "could not move the release into place"
    for f in common.sh boot.sh update.sh mods.sh ctl.sh; do cp $B/v/$rel/sys/$f $B/$f.new && chmod 700 $B/$f.new && sync && mv $B/$f.new $B/$f || die "could not write $f: boot start is off, install again"; done
    cmd="/system/bin/sh $B/boot.sh </dev/null >/dev/null 2>&1 & : upgrade_test"
    put $B/hookcmd "$cmd"; printf 'upgrade_tag:client_saved_cmd_size\nvalue:0x%x\n' ${#cmd} > $B/hooktag
    cp $B/v/$rel/sys/known $B/known
    put $S/build "$(getprop ro.dji.build.version)"; put $S/external "$(getprop dji.prop.external_version)"
    put $S/fails 0; put $S/modfails 0; rm -f $S/fault $S/update $S/boots $S/newboots $S/phase $S/cuts $S/modcuts $S/modrun $S/modskip
    cur=$(cat $B/current 2>/dev/null)
    if [ "$cur" != "$rel" ]; then [ -n "$cur" ] && put $B/previous "$cur"; : > $S/trial; fi
    put $B/current "$rel"; rm -rf $B/v/$rel.old
    for d in $B/v/$rel/mods/*; do d=${d##*/}; [ -f $S/off/$d ] && core $d && rm -f $S/off/$d; done     # an install starts core parts afresh
    for d in $B/v/*; do d=${d##*/}; [ "$d" = "$rel" ] || [ "$d" = "$(cat $B/previous 2>/dev/null)" ] || rm -rf "$B/v/$d"; done
    rm -f $S/enabled $S/bootstart; sync
    for f in $B/log/mod.*.log; do m=${f##*/mod.}; [ -d $B/v/$rel/mods/${m%.log} ] || rm -f $f $f.1; done
    log "installed $rel"; echo "installed $rel; boot start off"
}

diag() {    # everything a report needs, only read. No serial numbers; recname's log has names of recordings.
    part() { echo; echo "=== $*"; }
    part status; run status; date
    part storage; df -k /data /cache; du -k -d 3 $B 2>/dev/null; grep media_rw /proc/mounts | cut -d' ' -f2,3
    part memory and load; head -5 /proc/meminfo; cat /proc/loadavg /sys/module/lowmemorykiller/parameters/adj /sys/module/lowmemorykiller/parameters/minfree 2>/dev/null; [ -d $X ] && du -sk $X
    part processes; ps -A -o PID,PPID,RSS,ETIME,NAME 2>/dev/null
    part services; getprop | grep '^\[init.svc\.'
    part usb; getprop sys.usb.state; cat /sys/class/android_usb/android0/state
    part free04 state; for f in $S/* $S/off/*; do [ -f $f ] && echo "${f#$S/}: $(head -c 200 $f)"; done
    part kernel: denied or killed; dmesg 2>/dev/null | grep -iE 'avc: +denied|out of memory|oom|segfault|lowmem' | tail -n 60
    for f in boot.log.1 boot.log mods.log.1 mods.log $(cd $B/log; ls mod.*.log.1 mod.*.log 2>/dev/null); do [ -f $B/log/$f ] || continue; part log $f; tail -c 49152 $B/log/$f; done; :
}

run() {
    c=$1; shift
    case "$c" in
    commit) commit "$1";;
    boot-on|boot-once)
        known $B/known && [ "$(getprop ro.dji.build.version)" = "$(cat $S/build)" ] || die "installed for another firmware: install again"
        [ $(num $S/fails 0) -lt $MAXFAIL ] || die "paused after failed starts: look at the log, then reset"
        rm -f $S/update $S/phase $S/cuts; : > $S/enabled
        if [ $c = boot-on ]; then : > $S/bootstart; else rm -f $S/bootstart; fi
        plant || die "could not queue (see the log)"; echo "queued for the next boot";;
    boot-off) rm -f $S/enabled $S/bootstart $S/update; sync; unplant || die "the hook holds a command that is not ours; left alone"; echo "boot start off: the next boot is stock";;
    update-on)
        rm -f $S/phase $S/cuts
        : > $S/enabled; : > $S/bootstart; put $S/boots 0; put $S/newboots 0; : > $S/update
        plant || die "could not queue"; echo "ready for a DJI update; mods stay off until you install again";;
    mods-on) : > $S/mods_on; put $S/modfails 0; rm -f $S/modcuts $S/modskip; stop_mods || die "the running mods do not stop"; start_mods; [ "$(bootmode)" = 1 ] && echo "mods on: they start at the next power-on from the battery" || echo "mods on";;
    mods-off) rm -f $S/mods_on; stop_mods || die "the mods do not stop: restart the unit"; echo "mods off";;
    mod-on|mod-off)
        good_name "$1" || die "bad mod name"; [ -d "$B/v/$(cat $B/current)/mods/$1" ] || die "no mod '$1'"
        [ $c = mod-off ] && core "$1" && die "$1 is a core part that other mods need: it stays on"
        mkdir -p $S/off; if [ $c = mod-on ]; then rm -f $S/off/$1; else : > $S/off/$1; fi
        if mods_run; then stop_mods || die "the mods do not stop"; put $S/modfails 0; start_mods; fi
        echo "$1 ${c#mod-}";;
    rollback)
        p=$(cat $B/previous 2>/dev/null); [ -n "$p" ] && [ -d "$B/v/$p" ] || die "no earlier release"
        stop_mods || die "the mods do not stop"; o=$(cat $B/current); put $B/current "$p"; put $B/previous "$o"; rm -f $S/trial; put $S/modfails 0
        [ -f $S/mods_on ] && start_mods; echo "now on $p";;
    reset) put $S/fails 0; put $S/modfails 0; rm -f $S/fault $S/phase $S/cuts $S/modcuts $S/modrun $S/modskip; echo "failure counts cleared";;
    fault) case "$1" in hang|noadb|charger|modhang) put $S/fault "$1";; none) rm -f $S/fault;; *) die "fault?";; esac; echo "fault: $1";;
    uninstall)
        stop_mods || die "the mods do not stop: restart the unit, then uninstall"
        rm -f $S/enabled $S/bootstart; sync; unplant || die "the hook holds a command that is not ours; left alone"
        echo "uninstalled; restart the unit for stock USB";;
    reboot) echo restarting; (sleep 2; sync; reboot) >/dev/null 2>&1 & ;;
    status)
        echo "product=$(getprop ro.product.device)"; echo "external=$(getprop dji.prop.external_version)"; echo "build=$(getprop ro.dji.build.version)"
        echo "known=$(known $D/known 2>/dev/null && echo 1 || echo 0)"; echo "uptime=$(sec)"; echo "bootmode=$(bootmode)"; echo "adb=$(adb_up && echo 1 || echo 0)"
        echo "camera=$(getprop init.svc.dji_camera3)"; echo "current=$(cat $B/current 2>/dev/null)"; echo "previous=$(cat $B/previous 2>/dev/null)"
        for f in enabled bootstart update mods_on trial; do echo "$f=$([ -f $S/$f ] && echo 1 || echo 0)"; done
        echo "fails=$(num $S/fails 0)"; echo "modfails=$(num $S/modfails 0)"; echo "cuts=$(num $S/cuts 0)"; echo "phase=$(cat $S/phase 2>/dev/null)"
        echo "hook=$(ours && echo ours || { [ -e $BLK ] && echo foreign || echo empty; })"; echo "o4mod=$([ -d /data/o4mod ] && echo 1 || echo 0)"
        mods_run || rm -f $B/run/mod.*     # left from an earlier start
        for d in $B/v/$(cat $B/current 2>/dev/null)/mods/*; do [ -f $d/mod.conf ] || continue; m=${d##*/}; echo "mod=$m $([ -f $S/off/$m ] && echo off || echo on) $(cat $B/run/mod.$m 2>/dev/null || echo stopped)"; done;;
    log) for f in boot mods $(cd $B/log; ls mod.*.log 2>/dev/null); do f=${f%.log}; echo "--- $f"; tail -n ${1:-60} $B/log/$f.log 2>/dev/null; done; :;;
    diag) diag;;
    *) die "unknown command '$c'";;
    esac
}
# One change at a time. (No flock: Android's shell does not pass descriptors above 2 on to programs.)
L=$B/run/lock
if ! mkdir $L 2>/dev/null; then
    p=$(cat $L/pid 2>/dev/null)
    if [ -z "$p" ]; then sleep 2; p=$(cat $L/pid 2>/dev/null); fi
    if [ -n "$p" ] && tr '\0' ' ' < /proc/$p/cmdline 2>/dev/null | grep -q ctl.sh; then
        echo "busy: another change is running" > $OUT.tmp; echo "rc=1" >> $OUT.tmp; mv $OUT.tmp $OUT; exit 1
    fi
    mkdir -p $L                 # left behind by a power cut
fi
echo $$ > $L/pid
( run "$@" ) > $OUT.tmp 2>&1; rc=$?
rm -rf $L
echo "rc=$rc" >> $OUT.tmp; mv $OUT.tmp $OUT
# the host reads the answer first
for d in $B/run/seen.*; do [ "$d" = $B/run/seen.$NONCE ] || rmdir $d; done 2>/dev/null
[ "$1" = uninstall ] && [ $rc = 0 ] && { sleep 6; rm -rf $B /dev/socket/free04; sync; }
exit $rc
