# On a normal Linux: gyrotap.c against a stand-in for DJI's library and plug-in
set -e; cd "$(dirname "$0")"; O=$(mktemp -d); trap 'rm -rf $O' EXIT
cat > $O/frwk.c <<'C'
#include <stdint.h>
typedef int (*h)(void *, void *, void *); typedef struct { h fn; void *a, *b; } e; typedef struct { void *x, *rt; uint16_t host; uint8_t p[6]; e **t; uint32_t *n; uint32_t sets; uint8_t q[60]; } at;
static at *A; int duss_event_create_client_with_attribution(void *a, void **c) { A = a; *c = a; return 7; }
int fire(void *m, void *u) { return A->t[2][0xf7].fn(A, m, u); }
C
cat > $O/plug.c <<'C'
#include <stdint.h>
#include <string.h>
typedef int (*h)(void *, void *, void *); typedef struct { h fn; void *a, *b; } e; typedef struct { void *x, *rt; uint16_t host; uint8_t p[6]; e **t; uint32_t *n; uint32_t sets; uint8_t q[60]; } at;
extern int duss_event_create_client_with_attribution(void *, void **); static int got; static int on(void *c, void *m, void *u) { (void)c; (void)m; got++; return *(int *)u; }
int count(void) { return got; }
int start(int host, int entries) { static e tab[0xf8]; static e *t[0xef]; static uint32_t n[0xef]; static at a; void *c; memset(tab, 0, sizeof tab); tab[0xf7].fn = on; t[2] = tab; n[2] = entries; a.host = host; a.t = t; a.n = n; a.sets = 0xef; return duss_event_create_client_with_attribution(&a, &c); }
C
cat > $O/main.c <<'C'
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern int fire(void *, void *);
int main(int c, char **v) {
    void *p = dlopen(v[1], RTLD_NOW); if (!p) return 9; int (*start)(int, int) = dlsym(p, "start"), (*count)(void) = dlsym(p, "count");
    int r = start(strtol(v[2], 0, 16), strtol(v[3], 0, 16)), n = c > 4 ? atoi(v[4]) : 5, u = 42, bad = r != 7; static uint8_t m[2000]; uint32_t l = 237; memcpy(m + 16, &l, 4); m[20] = 10;
    for (int i = 0; i < n; i++) { if (i == 2) l = 1500, memcpy(m + 16, &l, 4); else l = 237, memcpy(m + 16, &l, 4); m[22] = i; bad |= fire(m, &u) != 42; }
    printf("%s %d", bad || count() != n ? "BROKEN" : "passed", count()); return bad;
}
C
gcc -shared -fPIC $O/frwk.c -o $O/libfrwk.so; gcc -shared -fPIC $O/plug.c -o $O/plug.so -L$O -lfrwk; gcc $O/main.c -o $O/main -L$O -lfrwk -ldl
gcc -Wall -Wextra -Werror -O2 -D_GNU_SOURCE -shared -fPIC -fvisibility=hidden -DTAP_FILE="\"$O/ring\"" gyrotap.c -o $O/tap.so -ldl; gcc -Wall -Wextra -Werror -O2 -D_GNU_SOURCE read.c -o $O/read
printf '#include "gyrotap.h"\n#include <stdio.h>\nint main(void){printf("%%zu",sizeof(tap_ring));}' > $O/z.c; gcc -I. $O/z.c -o $O/z; Z=$($O/z); echo "ring $Z bytes"; export LD_LIBRARY_PATH=$O
t() { : > $O/ring; [ -z "$4" ] || head -c $4 /dev/zero > $O/ring; r=$(LD_PRELOAD=$O/tap.so $O/main $O/plug.so $2 $3 $6); n=$(od -An -tu4 -N4 $O/ring | tr -d ' '); [ "${r% *}" = passed ] && [ "${n:-0}" = $5 ] && echo "ok   $1 ($r, copied ${n:-0})" || { echo "FAIL $1: $r copied $n"; exit 1; }; }
t "copies, passes everything on, leaves an oversized message out" 206 f8 $Z 4
t "more than fits: goes round" 206 f8 $Z 2999 3000
t "another client is left alone" 200 f8 $Z 0
t "another table size is left alone" 206 f0 $Z 0
t "no memory file: only passes on" 206 f8 "" 0
t "a memory file of the wrong size: only passes on" 206 f8 1000 0
