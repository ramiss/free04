#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# ctl.sh, boot.sh and mods.sh on a normal Linux: Android's commands are stand-ins, paths are moved to a
# temporary folder. `sys_test.sh cuts` = starts that lose power, without it all the rest. Shows the logic, not the unit's behaviour.
set -u; cd "$(dirname "$0")/../.."; T=$(mktemp -d); trap 'rm -rf $T' EXIT; fail=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
SH=$(command -v mksh || command -v dash); B=$T/data/free04; H=$T/cache; P=$T/prop
mkdir -p $T/bin $P $H $T/src; : > $H/upgrade_info
cat > $T/bin/getprop <<E
#!/bin/sh
cat "$P/\$1" 2>/dev/null
E
cat > $T/bin/setprop <<E
#!/bin/sh
printf %s "\$2" > "$P/\$1"
[ "\$1" = sys.usb.config ] && { printf %s "\$2" > $P/sys.usb.state; case "\$2" in *adb*) echo running;; *) echo stopped;; esac > $P/init.svc.adbd; }
exit 0
E
printf '#!/bin/sh\nexit 0\n' > $T/bin/chown
printf '#!/bin/sh\necho x; echo "x 1 1 ${F4_FREE:-50000} 1 x"\n' > $T/bin/df
printf '#!/bin/sh\n[ "$F4_SLOW" ] && exec /bin/sleep .06\nexec /bin/sleep 0.0${1#0.}\n' > $T/bin/sleep; chmod 700 $T/bin/*
# waiting is a hundred times shorter here, so a real, slow disk write would change the order of things
printf '#!/bin/sh\nexit 0\n' > $T/bin/sync; chmod 700 $T/bin/sync
reason() { printf "x\n<3> boot reason : (%s)\n" "$1" > $T/klog; }; reason "Cold Boot"
export F4_SLOW= F4_KLOG=$T/klog PATH=$T/bin:$PATH F4_ROOT=$B F4_HOOK=$H F4_BIN=$T/ram
for f in device/sys/*.sh; do sed "s#/data/free04#$B#g;s#/data/o4mod#$T/data/o4mod#g;s#/system/bin/sh#$SH#g;s#/proc/net/tcp6\?#/dev/null#g;s#> \$KMSG#>> \$KLOG#g;s#/sys/devices/platform/soc/soc:bootmode/bootmode#$T/bootmode#" $f > $T/src/${f##*/}; done
echo 0 > $T/bootmode
p() { printf %s "$2" > $P/$1; }
p ro.product.device e3t_za530; p dji.prop.external_version 01.00.05.00; p ro.dji.build.version 10.00.18.08
usb() { p init.svc.start_dji_system stopped; p sys.usb.state rndis,mass_storage,bulk,acm; }; usb
ctl() { local d=$B; [ "$1" = commit ] && d=$B/stage/sys; N=$((${N:-0} + 1)); $SH $d/ctl.sh a$N "$@" >/dev/null 2>&1; A=$(cat $B/run/ctl.a$N 2>/dev/null); rm -f $B/run/ctl.a$N; [ "${A##*rc=}" = 0 ]; }
stage() { rm -rf $B/stage; mkdir -p $B/stage/sys $B/stage/mods/m/bin; cp $T/src/*.sh $B/stage/sys; echo "e3t_za530 01.00.05.00 10.00.18.08" > $B/stage/sys/known
  printf '#!/bin/sh\necho "$2" > %s/started\n' $T > $B/stage/f4d; echo bin=x > $B/stage/mods/m/mod.conf; echo ${1:-1} > $B/stage/mods/m/bin/x; (cd $B/stage; find . -type f ! -name manifest | sed 's#^\./##' | while read f; do echo "$(sha256sum < $f | cut -d' ' -f1)  $f"; done > ../m; mv ../m manifest); }
hook() { cmp -s $H/UP_INFO_BLK_UP_TEST_SAVED_CMD $B/hookcmd; }
boot() { rm -f $H/UP_INFO*; : > $H/upgrade_info; usb; $SH $B/boot.sh >/dev/null 2>&1; }   # DJI's reader uses the command up

stage; echo x >> $B/stage/f4d; ok "a damaged upload is refused" '! ctl commit r1 && [ ! -e $B/current ]'
stage; : > $B/stage/extra; ok "an extra file is refused" '! ctl commit r1'
stage; ln -s /etc/passwd $B/stage/l; ok "a link is refused" '! ctl commit r1'
stage; p ro.dji.build.version 9; ok "unknown firmware is refused" '! ctl commit r1'; p ro.dji.build.version 10.00.18.08
stage; echo other > $H/UP_INFO_BLK_UP_TEST_SAVED_CMD; ok "a foreign hook is refused, and left alone" '! ctl commit r1 && grep -q other $H/UP_INFO_BLK_UP_TEST_SAVED_CMD'; rm $H/UP_INFO*
export F4_FREE=100; ok "a full disk is refused" '! ctl commit r1'; unset F4_FREE
mkdir -p $T/data/o4mod; : > $T/data/o4mod/enabled; ok "an active o4mod is refused" '! ctl commit r1'; rm -r $T/data/o4mod
ok "install" 'ctl commit r1 && [ "$(cat $B/current)" = r1 ]'
ok "boot start is off afterwards" '! hook && [ ! -e $B/state/enabled ]'
ok "boot-on queues the hook" 'ctl boot-on && hook'
ok "tag and command length agree" '[ "$(sed -n "s/value://p" $H/upgrade_info)" = "$(printf 0x%x $(stat -c %s $B/hookcmd))" ]'
boot; ok "a healthy boot queues the next one" 'hook && [ "$(cat $B/state/fails)" = 0 ] && grep -q adb $P/sys.usb.state'
rm -f $H/UP_INFO*; : > $H/upgrade_info; p init.svc.start_dji_system stopped; p sys.usb.state rndis,mass_storage,bulk,acm,adb; p init.svc.adbd running; $SH $B/boot.sh >/dev/null 2>&1; ok "a computer turned root ADB on first: healthy, queued, not switched twice" 'hook && [ "$(cat $B/state/fails)" = 0 ] && tail -4 $B/log/boot.log | grep -q "on already" && grep -q adb $P/sys.usb.state'
ctl fault noadb; boot; ok "ADB failure: stock USB is back, nothing queued" '! hook && [ "$(cat $P/sys.usb.state)" = rndis,mass_storage,bulk,acm ] && [ "$(cat $B/state/fails)" = 1 ]'
boot; ok "two failures pause" '[ "$(cat $B/state/fails)" = 2 ] && ! ctl boot-on'
ok "reset, on again" 'ctl reset && ctl boot-on && hook'
echo 1 > $T/bootmode; boot; ok "charger mode only queues" 'hook && [ "$(cat $B/state/fails)" = 0 ] && ! grep -q adb $P/sys.usb.state'; echo 0 > $T/bootmode
p ro.dji.build.version 9; boot; ok "changed firmware: nothing is touched" '! hook && ! grep -q adb $P/sys.usb.state'; p ro.dji.build.version 10.00.18.08
ok "boot-once" 'ctl boot-once && hook'; boot; ok "is used up once" '! hook && grep -q adb $P/sys.usb.state'
echo 1 > $T/bootmode; ctl boot-once; boot; ok "charger mode does not use up the one start" 'hook && ! grep -q adb $P/sys.usb.state'; echo 0 > $T/bootmode
if [ "${1:-}" = cuts ]; then
# --- pulled batteries: the script is really killed on its way, like by a power cut ---
S=$B/state; v() { cat $S/$1 2>/dev/null; }
pull() { rm -f $H/UP_INFO*; : > $H/upgrade_info; usb; [ $1 = quiet ] && p init.svc.start_dji_system running; F4_SLOW=1 setsid $SH $B/boot.sh >/dev/null 2>&1 & b=$!; k=0; until [ "$(v phase)" = $1 ] || [ $k -gt 200 ]; do k=$((k + 1)); /bin/sleep .02; done; [ $1 = quiet ] && /bin/sleep .3; kill -9 -$b; wait $b 2>/dev/null; usb; }
stock() { ! grep -q adb $P/sys.usb.state; }
ctl reset; ctl boot-on; for i in 1 2 3 4 5 6 7 8 9; do pull quiet; done; ok "nine quick plugs in a row: queued, nothing counted" 'hook && [ "$(v fails)" = 0 ] && [ -z "$(v cuts)" ]'
boot; ok "and the next start is a normal one" 'hook && ! stock && [ "$(v phase)" = done ]'
pull risk; ok "power lost half way: still queued" 'hook && [ "$(v phase)" = risk ]'
boot; ok "the start after it is stock, and queued" 'hook && stock && [ "$(v fails)" = 0 ] && [ "$(v cuts)" = 1 ]'
boot; ok "the one after that is normal and forgets the cut" 'hook && ! stock && [ "$(v cuts)" = 0 ]'
pull risk; echo 1 > $T/bootmode; boot; ok "USB only after a cut: nothing started, the stock start is still owed" 'hook && stock && [ "$(v phase)" = rest ]'; echo 0 > $T/bootmode; boot; ok "and comes with the battery" 'hook && stock && [ "$(v phase)" = done ]'
ctl reset; ctl boot-on; n=0; while hook && [ $n -lt 20 ]; do pull risk; boot; n=$((n + 1)); done; ok "six cuts half way in a row pause" '[ $n = 6 ] && ! hook && [ "$(v fails)" = 2 ] && ! ctl boot-on'
ctl reset; ctl boot-on; pull risk; reason "ap rst by ap sw"; boot; ok "restarted by itself: a failed start, stock, and boot start is off" '! hook && stock && [ "$(v fails)" = 1 ]'
ctl reset; ctl boot-on; reason "Cold Boot"; pull risk; echo "<6> boot reason : (SW SCP crash)" >> $T/klog; boot; ok "two reasons at once: taken as a crash" '! hook && [ "$(v fails)" = 1 ]'
ctl reset; ctl boot-on; pull risk; echo nothing > $T/klog; boot; ok "reason not known: as strict as a crash" '! hook && [ "$(v fails)" = 1 ]'; reason "Cold Boot"
ctl reset; ctl boot-on; pull quiet; reason "ap rst by ap sw"; boot; ok "a restart in the quiet part counts too" '! hook && [ "$(v fails)" = 1 ]'; reason "Cold Boot"
ctl reset; ctl boot-once; pull quiet; ok "next power-on only: a quick plug does not use it up" hook; pull risk; ok "a real start does" '! hook'
ctl reset; ctl boot-on; lost() { echo 1 > $S/modfails; : > $S/modrun; }
lost; boot; ok "power lost before the mods were proven: not their fault" '[ "$(v modfails)" = 0 ] && [ "$(v modcuts)" = 1 ] && [ ! -e $S/modskip ]'; : > $S/mods_on
lost; boot; ok "the second time in a row: one start without mods" '[ "$(v modfails)" = 0 ] && [ ! -e $S/modrun ] && [ ! -e $S/modskip ] && grep -q "goes without mods" $B/log/boot.log && ! stock'
lost; reason "ap rst by ap sw"; rm -f $S/mods_on; boot; ok "restarted by itself while the mods were unproven: stays counted" '[ "$(v modfails)" = 1 ]'; reason "Cold Boot"; ctl reset
exit $fail
fi
ok "boot-off" 'ctl boot-on && ctl boot-off && ! hook'
echo 1 > $T/bootmode; rm -f $T/started; ctl mods-on; /bin/sleep .3; ok "charger mode: mods-on only notes it" '[ -e $B/state/mods_on ] && [ ! -e $T/started ] && [ "$(cat $B/state/modfails)" = 0 ]'; echo 0 > $T/bootmode
ctl mods-on; /bin/sleep .3; ok "mods-on starts the current release, from the runnable copy" '[ "$(cat $T/started)" = r1 ] && [ -x $T/ram/m/x ]'
cat > $T/kick <<K
#!/bin/sh
[ -e $T/deaf ] && { echo "answer: -1"; exit 1; }
[ -e $T/lost ] && exit 0
sh -c "\$1"; sh -c "\$1"; echo "answer: 1, status 0"
K
cp $T/kick $B/v/r1/f4kick; starts() { grep -c "starting mods" $B/log/boot.log; }
for how in "" deaf lost; do rm -f $T/deaf $T/lost $T/started; [ "$how" ] && : > $T/$how; ctl reset; ctl boot-on; a=$(starts); boot; /bin/sleep .4; ok "at power-on the mods start once, service: ${how:-well}" '[ -e $T/started ] && [ $(starts) = $((a + 1)) ]'; done
rm -f $T/deaf $T/lost; first() { grep -E "starting mods|root ADB healthy" $B/log/boot.log | tail -2 | head -1; }
rm -f $B/state/trial; echo 0 > $B/state/modfails; ctl reset; ctl boot-on; rm -f $B/state/trial; a=$(starts); boot; /bin/sleep .4; ok "a proven release starts before ADB is up, once" '[ $(starts) = $((a + 1)) ] && first | grep -q "starting mods" && hook'
echo 1 > $B/state/modfails; ctl boot-on; a=$(starts); boot; /bin/sleep .4; ok "one whose last start failed waits for ADB" '[ $(starts) = $((a + 1)) ] && first | grep -q "root ADB"'
echo 0 > $B/state/modfails; : > $B/state/trial; ctl boot-on; a=$(starts); boot; /bin/sleep .4; ok "a new release waits for ADB" '[ $(starts) = $((a + 1)) ] && first | grep -q "root ADB"'
rm -f $B/state/trial; echo 0 > $B/state/modfails; : > $T/deaf; ctl boot-on; a=$(starts); boot; /bin/sleep .4; ok "no early start without the service: started later, once" '[ $(starts) = $((a + 1)) ] && hook'; rm -f $T/deaf
ctl boot-off; ctl reset; stage 2; ok "second release" 'ctl commit r2 && [ "$(cat $B/previous)" = r1 ] && [ -e $B/state/trial ]'
for i in 1 2 3; do $SH $B/mods.sh; done; ok "a new release that fails twice goes back" '[ "$(cat $B/current)" = r1 ] && [ "$(cat $T/started)" = r1 ]'
for i in 1 2 3; do rm -f $T/started; $SH $B/mods.sh; done; ok "then mods pause" '[ ! -e $T/started ]'
ok "mod-off and status" 'ctl mod-off m && ctl status && echo "$A" | grep -q "^mod=m off" && echo "$A" | grep -q "^current=r1"'
echo core=1 >> $B/v/r1/mods/m/mod.conf; ctl mod-on m; ok "a core part cannot be switched off" '! ctl mod-off m && echo "$A" | grep -q "core part" && [ ! -e $B/state/off/m ]'
ok "a repeated request does nothing" 'ctl reset; echo 1 > $B/state/fails; $SH $B/ctl.sh a$N reset; [ "$(cat $B/state/fails)" = 1 ] && [ ! -e $B/run/ctl.a$N ]'; ctl reset
mkdir $B/run/lock; echo 999999 > $B/run/lock/pid; ok "a lock left by a power cut is taken over" 'ctl status && [ ! -e $B/run/lock ]'
(exec -a ctl.sh /bin/sleep 3) & mkdir $B/run/lock; echo $! > $B/run/lock/pid; /bin/sleep .1; ok "two changes at once are refused" '! ctl status && echo "$A" | grep -q busy'; rm -r $B/run/lock
echo hello > $B/log/mod.m.log; ok "log and diagnostics hold the mod's log" 'ctl log 5 && echo "$A" | grep -q "^--- mod.m" && ctl diag && echo "$A" | grep -q "^=== log mod.m.log" && echo "$A" | grep -q hello'
mkdir -p $T/ram; : > $T/ram/f4d; /bin/sleep 30 & other=$!; echo $other > $B/run/f4d.pid
ok "a number left by a power cut, now of another program, is no running mod" 'ctl mods-off && [ ! -e $B/run/f4d.pid ] && kill -0 $other'; kill $other
(exec -a f4d /bin/bash -c "until [ -e $B/run/stop ]; do /bin/sleep .1; done; rm $B/run/f4d.pid; : \$BASHPID") & echo $! > $B/run/f4d.pid; /bin/sleep .2
ok "running mods are asked to stop, and waited for" 'ctl mod-on m && [ "${A%%rc=*}" = "m on
" ]'
ok "unknown command" '! ctl nonsense'
ctl boot-on; ok "uninstall removes everything" 'ctl uninstall; [ ! -e $B ] && [ ! -e $H/UP_INFO_BLK_UP_TEST_SAVED_CMD ]'
exit $fail
