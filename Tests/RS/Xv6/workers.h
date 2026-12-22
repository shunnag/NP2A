// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One ordinary fork per logical processor reported by CPUID. Sleep on
// a pipe so that the parent can release all the jobs together. Check all
// registers and memory against the host's independent C implementation.
#include "answers.h"
extern void compute(uint *, uint);

static void workers(void)
{
  uint a, b, c, d;
  asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1) : "memory");
  int n = (b >> 16) & 255;
  int gate[2], complete[2];
  if (n < 1 || n > 8 || pipe(gate) < 0 || pipe(complete) < 0) fail();
  for (int i = 0; i < n; i++) {
    int pid = fork();
    if (pid < 0) fail();
    if (pid) continue;
    close(gate[1]);
    close(complete[0]);
    uint s[8] = {0x139ac574u+i, 0x9bb80395u, 0x681dbb27u, 0x52685201u};
    for (int k = 0; k < 4; k++) s[k+4] = s[k];
    char mark;
    if (read(gate[0], &mark, 1) != 1) fail();
    compute(s, (GROUPS+1) * 65536u);
    for (int k = 0; k < 8; k++) if (s[k] != answers[i][k]) fail();
    if (write(complete[1], &i, sizeof(i)) != sizeof(i)) fail();
    exit();
  }
  close(gate[0]);
  close(complete[1]);
  sleep(2);
  printf(1, "RS workers begin\n");
  if (write(gate[1], "12345678", n) != n) fail();
  close(gate[1]);
  int jobs = 0, id;
  for (int k = 0; k < n; k++) {
    if (read(complete[0], &id, sizeof(id)) != sizeof(id) || id < 0 || id >= n) fail();
    jobs |= 1 << id;
  }
  if (jobs != (1 << n) - 1) fail();
  printf(1, "RS workers OK %d\n", n);
  close(complete[0]);
  for (int k = 0; k < n; k++) if (wait() < 0) fail();
}
