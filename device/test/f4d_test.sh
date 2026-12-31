#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# f4d on a normal Linux: f4d_test.sh <f4d built with -DHEALTH_S=2 -DCRASH_WINDOW_S=12>
# Every scenario has its own folder, so they all run at once.
set -u; F=$1; A=$(mktemp -d); trap 'rm -rf $A' EXIT; fail=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }
mod() { mkdir -p $T/v/r1/mods/$1/bin; printf 'bin=run\nargs=a b\nmem_mb=%s\n' "${3:-16}" > $T/v/r1/mods/$1/mod.conf; printf '#!/bin/bash\n%s\n' "$2" > $T/v/r1/mods/$1/bin/run; chmod 700 $T/v/r1/mods/$1/bin/run; }
new() { rm -rf $T/*; mkdir -p $T/{state/off,run,log,v/r1/mods}; echo running > $T/cam; echo "MemAvailable: 200000 kB" > $T/mem; echo 1 > $T/state/modfails; }
start() { F4_CAMERA=$T/cam F4_MEMINFO=$T/mem $F $T r1 & pid=$!; }
halt() { echo stop > $T/run/stop; wait $pid; }

s0() {
    new; mod good 'echo "args $1 $2 id $F4_MOD"; ulimit -d; cat /proc/self/oom_score_adj; nice; sleep 1000 & echo $! > $F4_ROOT/kid; wait'; mod bad 'exit 3'; mod once 'exit 0'; : > $T/state/trial
    start; sleep 9
    ok "a good mod runs" '[ "$(cat $T/run/mod.good)" = running ]'
    ok "arguments and id" 'grep -q "args a b id good" $T/log/mod.good.log'
    ok "limits" 'grep -q "good: 16384" $T/log/mod.good.log && grep -q "good: 11$" $T/log/mod.good.log && grep -q "good: 10$" $T/log/mod.good.log'
    ok "a crashing mod is switched off after 3 crashes" '[ "$(cat $T/run/mod.bad)" = crashed ] && [ "$(cat $T/state/bad.bad)" = 1 ] && [ $(grep -c "bad started" $T/log/mods.log) = 3 ]'
    ok "a finished mod is not restarted" '[ "$(cat $T/run/mod.once)" = finished ]'
    ok "healthy clears the failure count and the trial" '[ "$(cat $T/state/modfails)" = 0 ] && [ ! -e $T/state/trial ]'
    kid=$(cat $T/kid); halt
    ok "stop leaves nothing behind" '! kill -0 $kid 2>/dev/null && [ ! -e $T/run/f4d.pid ] && [ ! -e $T/run/stop ]'
    start; sleep 6; ok "a second bad boot: off for good" '[ -e $T/state/off/bad ]'; halt
    start; sleep 1; ok "stays off" '[ "$(cat $T/run/mod.bad)" = off ]'; halt
    
}
s1() {
    new; mod good 'sleep 1000'; start; sleep 1; for i in 1 2; do echo restarting > $T/cam; sleep .6; echo running > $T/cam; sleep .6; done; sleep 1
    ok "camera restarts stop all mods" '! kill -0 $pid 2>/dev/null && grep -q "camera service keeps" $T/log/mods.log'
    ok "and count as a failed start" '[ "$(cat $T/state/modfails)" = 1 ]'
}
s2() {
    new; mod good 'sleep 1000'; echo "MemAvailable: 20000 kB" > $T/mem; start; sleep 8
    ok "low memory stops all mods" '! kill -0 $pid 2>/dev/null && grep -q "below 40 MB" $T/log/mods.log'
}
s3() {
    new; mod loud 'while :; do echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx; done'; start; sleep 4; halt
    ok "a flood of output is limited" '[ $(stat -c %s $T/log/mod.loud.log) -lt 50000 ] && grep -q "lines dropped" $T/log/mod.loud.log'
    ok "and stays out of the supervisor's log" '! grep -q xxxx $T/log/mods.log'
    head -c 131000 /dev/zero | tr '\0' x > $T/log/mod.loud.log; start; sleep 2; halt
    ok "a full mod log rolls over" '[ $(stat -c %s $T/log/mod.loud.log.1) -le 131072 ] && [ $(stat -c %s $T/log/mod.loud.log) -lt 131072 ]'
}
s4() {
    new; mod hog 'x=x; while :; do x=$x$x; done' 8; start; sleep 4; halt; ok "memory limit holds" 'grep -q "hog ended\|hog died" $T/log/mods.log'
}
s5() {
    new; mod slow 'sleep 2.2; exit 1'; echo 1 > $T/state/bad.slow; start; sleep 4; ok "a mod that came back after a crash says so" '[ "$(cat $T/run/mod.slow)" = restarted ]'; sleep 9
    ok "a mod that crashes after the health check still counts" '[ -e $T/state/off/slow ]'; halt
}
s6() {
    new; mod good 'sleep 1000'; echo 1 > $T/state/bad.good; start; sleep 13.5
    ok "a mod that ran long enough is cleared" '[ ! -e $T/state/bad.good ]'; halt
}
for s in s0 s1 s2 s3 s4 s5 s6; do (T=$A/$s; mkdir $T; $s > $A/$s.log 2>&1; exit $fail) & p="${p:-} $!"; done
bad=0; for j in $p; do wait $j || bad=1; done; cat $A/*.log; exit $bad
