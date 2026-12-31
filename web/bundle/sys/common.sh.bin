# SPDX-License-Identifier: AGPL-3.0-or-later
# Shared by boot.sh, update.sh and ctl.sh. Writes only $B/** and the two hook files in $H.
B=${F4_ROOT:-/data/free04}
H=${F4_HOOK:-/cache/upgrade_test}
S=$B/state
TAG=$H/upgrade_info
BLK=$H/UP_INFO_BLK_UP_TEST_SAVED_CMD
STOCK=rndis,mass_storage,bulk,acm
WITHADB=$STOCK,adb
MAXFAIL=2
MAXCUT=6          # starts in a row that lost power half way, before they count as failed
KMSG=${F4_KMSG:-/dev/kmsg}; KLOG=${F4_KLOG:-/blackbox/system/kmsg.log}
umask 077

up() { cut -d' ' -f1 /proc/uptime; }
sec() { cut -d. -f1 /proc/uptime; }
log() {
    [ "$(stat -c %s $B/log/boot.log 2>/dev/null || echo 0)" -gt 65536 ] && mv $B/log/boot.log $B/log/boot.log.1
    echo "$(date '+%Y-%m-%d %H:%M:%S') [$(up)] $WHO: $*" >> $B/log/boot.log
}
# Atomic: a power cut leaves the old or the new content, never half of it.
put() { printf '%s' "$2" > "$1.new" && sync && mv "$1.new" "$1" && sync; }
num() { v=$(cat "$1" 2>/dev/null); case "$v" in ''|*[!0-9]*) echo "$2";; *) echo "$v";; esac; }
bootmode() {
    [ "$(cat $S/fault 2>/dev/null)" = charger ] && { echo 1; return; }
    cat /sys/devices/platform/soc/soc:bootmode/bootmode 2>/dev/null
}

# --- the boot hook: DJI's upgrade_test runs one saved command as root and deletes it ---
ours() { cmp -s $BLK $B/hookcmd && cmp -s $TAG $B/hooktag; }
plant() {   # 0 = our command is there, read back; never replaces a command that is not ours
    ours && return 0
    # one of the two files alone may be ours: DJI's reader deletes them one after the other
    if { [ -e "$BLK" ] && ! cmp -s $BLK $B/hookcmd; } || { [ -s "$TAG" ] && ! cmp -s $TAG $B/hooktag; }; then [ "$1" = quiet ] || log "the hook holds something that is not ours: not queueing"; return 1; fi
    cp $B/hookcmd $BLK.new && sync && mv $BLK.new $BLK && cp $B/hooktag $TAG.new && sync && mv $TAG.new $TAG && sync
    ours && return 0
    rm -f $BLK $BLK.new $TAG.new; : > $TAG; sync; [ "$1" = quiet ] || log "the hook did not read back as written: removed"; return 1
}
unplant() {
    if [ -e "$BLK" ] && ! cmp -s $BLK $B/hookcmd; then return 1; fi
    rm -f $BLK; cmp -s $TAG $B/hooktag && : > $TAG; sync; [ ! -e $BLK ]
}
# Queues the next start at once and for <n> x 0.2 s again whenever DJI's reader, which cleans up when it ends, took it away.
# So a battery that is pulled after a few seconds finds the next start queued.
hold() { h=0; while [ $h -lt $1 ]; do [ -f $S/enabled ] || { unplant; return 1; }; ours || plant quiet; h=$((h + 1)); sleep 0.2; done; ours; }

# Why did the unit start? cold = power was off, warm = it restarted itself (crash, watchdog, command), else unknown. The
# kernel says so in its log; our own line in it proves that the file is of this start. Waits 8 s at most.
why_started() {
    w="free04-$$-$(up)"; echo "$w" > $KMSG 2>/dev/null; j=0
    until grep -qF "$w" $KLOG 2>/dev/null; do      # the kernel may drop a line when many come at once: say it again
        j=$((j + 1)); [ $j -gt 40 ] && { echo unknown; return; }; [ $((j % 10)) = 0 ] && echo "$w" > $KMSG 2>/dev/null; sleep 0.2; done
    r=$(head -n 600 $KLOG | grep -F "boot reason : (")
    case "$r" in '') echo unknown;; *"boot reason : ("*"boot reason : ("*) echo warm;; *"(Cold Boot)"*) echo cold;; *) echo warm;; esac
}
# state/phase says how far the last start came:
#   quiet  nothing was touched yet      risk  switching USB or starting mods      done  root ADB was healthy
#   rest   it lost power in `risk`: the next start from the battery stays stock
# state/modskip: leave the mods out of the next start.
# state/modrun is there from the start of the mods until f4d has judged them.
judge() {   # what does the end of the last start mean? 1 = stop here, boot start is off
    ph=$(cat $S/phase 2>/dev/null); [ -f $S/modrun ] && mr=1 || mr=
    [ "$ph" = risk ] || [ "$ph" = quiet ] || [ -n "$mr" ] || return 0
    why=$(why_started); log "the last start ended early ($ph${mr:+, mods not judged yet}), this one is $why"
    if [ -n "$mr" ]; then       # mods.sh has counted that start as failed; losing power is no fault of the mods
        c=$(($(num $S/modcuts 0) + 1)); m=$(num $S/modfails 0)
        [ $why = cold ] && [ $c -lt $MAXCUT ] && [ $m -gt 0 ] && { put $S/modcuts $c; put $S/modfails $((m - 1)); [ $((c % 2)) = 0 ] && : > $S/modskip; }      # never more than two unproven starts in a row
        rm -f $S/modrun; sync
    fi
    case "$ph:$why" in
    risk:cold)
        c=$(($(num $S/cuts 0) + 1)); put $S/cuts $c
        [ $c -lt $MAXCUT ] && { put $S/phase rest; return 0; }
        log "$c starts in a row lost power half way: paused"; put $S/fails $MAXFAIL;;
    risk:*|quiet:warm) n=$(($(num $S/fails 0) + 1)); put $S/fails $n; log "counts as a failed start ($n)";;
    *) return 0;;
    esac
    put $S/phase done; unplant; return 1
}
# Charger mode (USB power only): DJI starts no camera or radio, and this boot used up the hook.
requeue_charger() {
    hold 30
    if plant; then log "bootmode '$bm': only queued the next boot"; else log "bootmode '$bm': could not queue"; fi
    exit 0
}

# --- root ADB, with a way back to stock USB ---
# A computer may have turned root ADB on already, while we were still waiting: just as good.
usb_ready() { [ "$(getprop init.svc.start_dji_system)" = stopped ] && { [ "$(getprop sys.usb.state)" = $STOCK ] || adb_up; }; }
adb_up() { [ "$(getprop init.svc.adbd)" = running ] && [ "$(getprop sys.usb.state)" = $WITHADB ]; }
adb_on() {  # 0 = healthy for 10 s; otherwise stock USB is back
    grep -qi ':13AD ' /proc/net/tcp /proc/net/tcp6 && { log "port 5037 is busy"; return 1; }
    if adb_up; then log "root ADB is on already"
    else
        log "switching USB"
        setprop service.adb.root 1; setprop sys.usb.config none; sleep 2
        [ "$(cat $S/fault 2>/dev/null)" = noadb ] || setprop sys.usb.config $WITHADB
    fi
    i=0; good=0
    while [ $i -lt 30 ]; do
        if adb_up; then good=$((good + 1)); [ $good -ge 10 ] && return 0; else good=0; fi
        i=$((i + 1)); sleep 1
    done
    log "ADB not healthy (adbd=$(getprop init.svc.adbd) usb=$(getprop sys.usb.state)): back to stock USB"
    setprop service.adb.root 0; setprop sys.usb.config none; sleep 2; setprop sys.usb.config $STOCK
    return 1
}
