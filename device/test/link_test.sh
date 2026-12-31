#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# link_test.sh <folder with f4linkd (-DSIM), linkpeer, recname>: the link and the filename mod against simulated goggles
set -u; X=$1; fail=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
A=$(mktemp -d); trap 'kill $(jobs -p) 2>/dev/null; rm -rf $A' EXIT
unit() { export F4_ROOT=$A/$1 F4_LINK=$A.$1 F4_SIM=$A/$1/sim; mkdir -p $F4_ROOT/run/outbox $F4_ROOT/state; [ "${2:-}" ] && echo "host=1c00 set=1 id=2" > $F4_ROOT/state/link.conf; $X/f4linkd > $F4_ROOT/log 2>&1 & }
unit off
unit a on
export F4_ROOT=$A/a F4_LINK=$A.a F4_SIM=$A/a/sim F4_MEDIA=$A/m; mkdir -p $A/m/emulated/DCIM/DJI_001 $A/m/card; echo x > $A/m/emulated/DCIM/DJI_001/DJI_1_0001_D.MP4
$X/recname > $A/rec & 
$X/linkpeer listen 20 > $A/l20 & sleep 1; $X/linkpeer 8 > $A/a/peer & sleep 1.5
(F4_LINK=$A.off; $X/linkpeer send 9 hi > $A/refused); ok "without a route nothing is sent" 'grep -q "result 0" $A/refused && grep -q "nothing is sent" $A/off/log'
$X/linkpeer send 9 "over a lossy link" > $A/s1 & s1=$!; $X/linkpeer send 2 6000 > $A/s2 & s2=$!; echo by-hand > $A/a/run/outbox/.t; mv $A/a/run/outbox/.t "$A/a/run/outbox/Test mod,17.x"
v=$A/m/emulated/DCIM/DJI_001/DJI_2_0002_D.MP4; for i in 1 2 3 4 5; do echo data >> $v; sleep 1; done
mkdir -p $A/m/card/DCIM/DJI_001; wait $s1 $s2; sleep 5.5; echo x > $A/m/card/DCIM/DJI_001/DJI_3_0003_D.MP4; sleep 1.5; rm -r $A/m/card; sleep 2.5
mkdir -p $A/rel/state $A/rel/run $A/none/state $A/none/run; echo off > $A/none/state/link.conf
for u in rel none; do F4_ROOT=$A/$u F4_LINK=$A.$u F4_SIM=$A/$u/sim timeout 1 $X/f4linkd host=1c00 set=7e id=04 > $A/$u/log 2>&1; done
ok "the release brings the route, link.conf can take it away" 'grep -q "route 0x1c00 7e/04" $A/rel/log && grep -q "nothing is sent" $A/none/log'
ok "a mod's message arrives" 'grep -q "got 9: over a lossy link" $A/a/peer && grep -q "result 1" $A/s1'
ok "6000 bytes come back whole" 'grep -q "mod got 2: 6000 bytes" $A/s2'
ok "the goggles can speak first" 'grep -q "from goggles" $A/l20'
ok "outbox" 'grep -q "got 17: by-hand" $A/a/peer && [ -z "$(ls $A/a/run/outbox)" ]'
ok "recording start and stop" 'grep -q "\"rec\":1,\"file\":\"DJI_001/DJI_2_0002_D.MP4\"" $A/a/peer && grep -q "\"rec\":0,\"file\":\"DJI_001/DJI_2_0002_D.MP4\"" $A/a/peer'
ok "an old video is not a recording" '! grep -q DJI_1_ $A/a/peer'
ok "a card that comes and goes" 'grep -q "recording DJI_001/DJI_3" $A/rec && grep -q "finished DJI_001/DJI_3" $A/rec'
export F4_ROOT=$A/q F4_LINK=$A.q F4_SIM=$A/a/sim; mkdir -p $F4_ROOT/run $F4_ROOT/state; echo "host=1c00 set=0 id=1 ask=1 wait=2" > $F4_ROOT/state/link.conf
$X/f4linkd > $A/q/log 2>&1 & sleep 1; [ ! -e $A/q/state/link.conf ] && ! grep -q asked $A/q/log; early=$?; sleep 2
ok "one delayed question, and the route is gone before it" '[ $early = 0 ] && [ $(grep -c "^asked 0x1c00" $A/q/log) = 1 ] && grep -q "nothing is sent" $A/q/log'
mkdir -p $A/un/run $A/un/state; echo CONFIGURED > $A/un/usb; echo "host=1c00 set=0 id=1 ask=1 unplug=1 at=1000" > $A/un/state/link.conf
(F4_ROOT=$A/un F4_LINK=$A.un F4_USB=$A/un/usb F4_SIM=$A/a/sim; export F4_ROOT F4_LINK F4_USB F4_SIM; exec $X/f4linkd > $A/un/log 2>&1) & sleep 2.5; grep -q "^asked" $A/un/log; before=$?; echo DISCONNECTED > $A/un/usb; sleep 4
ok "a question that waits for unplugging" '[ $before = 1 ] && [ $(grep -c "^asked 0x1c00" $A/un/log) = 1 ]'
export F4_PRODUCT=e3t_za5305 F4_BIN=$A/bin; mkdir -p $F4_BIN; unit s on; F4_LINK=$A.s; sleep .3; for v in 301 455; do echo "x: wl_mgr: power_ctrl: motor_status 0 , temp_status 0"; echo "x]:  e3t_temperature_group, 0<-> $v,   0"; echo "x]:  s2_temperature_group, 0<->   0,   0"; done > $A/syslog; for v in 0 1; do echo "I DUSS73  : wl_mgr: power_ctrl: sdr_comm_set: version 0 , seq_id 15, ack_type 0, agent_type SDR, power_level $v , scenario 0x204 , priv_len 36 "; done >> $A/syslog; echo "wl_mgr: power_ctrl: sdr_comm_set: version 0 , seq_id 17, ack_type 0, agent_type SDR, power_level 5 , scenario 0x204" > $A/nolink.log; { head -c 65520 /dev/zero | tr "\0" x; echo " set imu device info is valid 1, imu_type 2"; head -c 9000 /dev/zero | tr "\0" x; } > $A/cam.1; (F4_CAMLOG=$A/cam F4_SYSLOG=$A/syslog F4_LINK=$A.s $X/au_stats > $A/s/st 2>&1) & sleep .3; F4_ASK='{"every":300,"for":2}' $X/linkpeer 0 > $A/s/peer &
echo " set imu device info is valid 1, imu_type 0" > $A/cam0; mkdir -p $A/bin0; (F4_PRODUCT=e3t_za530 F4_BIN=$A/bin0 F4_CAMLOG=$A/cam0 F4_SYSLOG=$A/nolink.log F4_LINK=$A.none $X/au_stats > /dev/null 2>&1) & sleep 6.5
ok "usage for the web page: one file, whole reading" '[ $(ls $F4_BIN/au_stats/now | wc -l) = 1 ] && ls $F4_BIN/au_stats/now | grep -qE "^up=[0-9]+,cpu=[0-9]+,f4cpu=[0-9]+,mem=[0-9]+_[0-9]+,f4mem=[0-9]+,f4data=[0-9]+,data=[0-9]+_[0-9]+"'
n=$(grep -c "goggles got 3: up=" $A/s/peer); ok "usage for the goggles, and the request runs out ($n answers)" '[ $n -ge 5 ] && [ $n -le 8 ]'
ok "temperature and motors: the latest lines of DJI's log, nothing for a sensor at 0" 'grep -q "goggles got 3: .*,chip=46,lowpower=1,motor=0" $A/s/peer && ! grep -q "radio=" $A/s/peer'
ok "the kind of gyro chip, from the older log, across two pieces; the model" 'grep -q "goggles got 3: .*,gyro=2,gyro_chip=ICM-40609-D,model=5305" $A/s/peer'
ok "gyro kind 0 has a name on the standard O4" 'ls $A/bin0/au_stats/now | grep -q "gyro=0,gyro_chip=ICM-40609-D,model=530"'
ok "no power mode while the radio is off" 'n0=$(ls $A/bin0/au_stats/now); [[ $n0 = *motor=* && $n0 != *lowpower* ]]'
ok "the goggles can ask how the link is" 'grep -qE "goggles got 4: rtt=[0-9]+,lost=[0-9]+" $A/s/peer'
[ $fail = 0 ] || { ls $F4_BIN/au_stats/now; tail -n 5 $A/s/log $A/s/peer $A/s/st; }
[ $fail = 0 ] || tail -n 20 $A/a/log $A/a/peer $A/rec $A/s1 $A/s2
exit $fail
