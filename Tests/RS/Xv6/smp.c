// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// xv6 user process. Make the kernel exercise independent address spaces,
// sleep/wakeup, preemption, pipe locks and file-system transactions.
#include "types.h"
#include "stat.h"
#include "user.h"
#include "fcntl.h"

enum { N = 16, WORDS = 4096 };

static void fail(void)
{
  printf(1, "RS FAIL\n");
  exit();
}

#if defined(GROUPS)
#include "workers.h"
#endif

int main(void)
{
#if defined(GROUPS)
  workers();
#endif
  int pipefd[2];
  uint *p = (uint *)sbrk(WORDS * 4);
  if ((int)p == -1 || pipe(pipefd) < 0) fail();
  for (uint i = 0; i < WORDS; i++) p[i] = i;
  for (int id = 0; id < N; id++) {
    int pid = fork();
    if (pid < 0) fail();
    if (pid) continue;
    close(pipefd[0]);
    uint mask = 1u << id;
    for (uint i = 0; i < WORDS; i++) {
      if (p[i] != i) fail();
      p[i] ^= mask;
    }
    for (int pass = 0; pass < 4; pass++) {
      if (getpid() <= 1) fail();
      for (uint i = 0; i < WORDS; i++) p[i] += (i ^ mask);
    }
    for (uint i = 0; i < WORDS; i++)
      if (p[i] != (i ^ mask) * 5u) fail();
    if (write(pipefd[1], &mask, sizeof(mask)) != sizeof(mask)) fail();
    exit();
  }
  close(pipefd[1]);
  uint set = 0, mask;
  for (int i = 0; i < N; i++) {
    if (read(pipefd[0], &mask, sizeof(mask)) != sizeof(mask) || (mask & set)) fail();
    set |= mask;
  }
  if (set != (1u << N) - 1) fail();
  for (int i = 0; i < N; i++) if (wait() < 0) fail();
  close(pipefd[0]);
  int fd = open("pages", O_CREATE|O_RDWR);
  if (fd < 0 || write(fd, p, WORDS * 4) != WORDS * 4) fail();
  close(fd);
  memset(p, 0, WORDS * 4);
  fd = open("pages", O_RDONLY);
  if (fd < 0 || read(fd, p, WORDS * 4) != WORDS * 4) fail();
  close(fd);
  if (unlink("pages") < 0) fail();
  for (uint i = 0; i < WORDS; i++) if (p[i] != i) fail();
  sleep(2);
  printf(1, "RS OK 16 children, 16 KiB each, pipe and file OK\n");
  exit();
}
