#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Starts the mod supervisor. f4d clears modfails once the mods were healthy for 35 s; after two
# starts that never got there, a new release goes back to the one before it, else mods pause.
WHO=mods
. /data/free04/common.sh || exit 1
[ "$1" = kicked ] && { mv -f $B/run/kick $B/run/kicked 2>/dev/null || exit 0; }      # boot.sh asked; only once
n=$(num $S/modfails 0)
if [ $n -ge $MAXFAIL ]; then
    prev=$(cat $B/previous 2>/dev/null)
    if [ -f $S/trial ] && [ -n "$prev" ] && [ -d "$B/v/$prev" ]; then
        log "release $(cat $B/current) failed $n starts: back to $prev"
        put $B/current "$prev"; rm -f $S/trial $B/previous; n=0
    else log "$n failed mod starts: mods paused"; exit 0; fi
fi
cur=$(cat $B/current); [ -f "$B/v/$cur/f4d" ] || { log "release '$cur' has no f4d"; exit 1; }
put $S/modfails $((n + 1)); : > $S/modrun; sync; rm -f $B/run/stop
log "starting mods of $cur as $(tr -d '\0' 2>/dev/null < /proc/self/attr/current)"
# SELinux lets this domain write programs to /data but not run them there. What it creates below
# /dev/socket (RAM, empty again after power-off) it may run, so the programs are copied there.
X=${F4_BIN:-/dev/socket/free04}; export F4_BIN=$X
rm -rf $X; mkdir -m 700 $X && cp $B/v/$cur/f4d $X/f4d || { log "cannot copy the programs to $X"; exit 1; }
for d in $B/v/$cur/mods/*/bin; do
    [ -d $d ] || continue
    m=${d%/bin}; mkdir $X/${m##*/} && cp $d/* $X/${m##*/}/ || { log "cannot copy ${m##*/}"; exit 1; }
done
chmod -R 700 $X
exec $X/f4d $B "$cur" </dev/null >/dev/null 2>&1
