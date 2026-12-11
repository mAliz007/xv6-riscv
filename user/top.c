#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"

// Matches kernel enum procstate in kernel/proc.h
#define ST_UNUSED   0
#define ST_USED     1
#define ST_SLEEPING 2
#define ST_RUNNABLE 3
#define ST_RUNNING  4
#define ST_ZOMBIE   5

static void
print_pad_str(const char *s, int width)
{
  int len = strlen(s);
  printf("%s", s);
  for (int i = len; i < width; i++)
    printf(" ");
}

static void
print_pad_uint(uint val, int width)
{
  char buf[16];
  int i = 0;
  uint v = val;
  if (v == 0) {
    buf[i++] = '0';
  } else {
    while (v > 0 && i < 15) {
      buf[i++] = '0' + (v % 10);
      v /= 10;
    }
  }
  for (int p = i; p < width; p++)
    printf(" ");
  while (--i >= 0)
    printf("%c", buf[i]);
}

static void
print_state_colored(int st)
{
  switch (st) {
  case ST_RUNNING:
    printf("\033[1;32mRUNNING \033[0m");
    break;
  case ST_RUNNABLE:
    printf("\033[1;33mRUNNABLE\033[0m");
    break;
  case ST_SLEEPING:
    printf("\033[36mSLEEPING\033[0m");
    break;
  case ST_ZOMBIE:
    printf("\033[1;31mZOMBIE  \033[0m");
    break;
  case ST_USED:
    printf("\033[35mUSED    \033[0m");
    break;
  default:
    printf("UNKNOWN ");
    break;
  }
}

static char *
policy_label(int p)
{
  if (p == SCHED_RR)
    return "ROUND-ROBIN";
  if (p == SCHED_PRIO)
    return "PRIORITY+AGING";
  if (p == SCHED_MLFQ)
    return "MLFQ (3-QUEUE)";
  return "UNKNOWN";
}

static void
print_bar(uint part, uint total, int width)
{
  int filled = 0;
  if (total > 0) {
    filled = (int)((part * width) / total);
    if (filled > width)
      filled = width;
  }
  printf("[");
  printf("\033[32m");
  for (int i = 0; i < filled; i++)
    printf("#");
  printf("\033[0m");
  for (int i = filled; i < width; i++)
    printf(".");
  printf("]");
}

int
main(int argc, char *argv[])
{
  int frames = 3; // Default: 3 live refreshes (pass e.g. `top 1` or `top 10`)
  int clear_screen = 1;

  if (argc >= 2) {
    frames = atoi(argv[1]);
    if (frames <= 0)
      frames = 1;
    if (frames == 1)
      clear_screen = 0;
  }

  struct pinfo *procs = malloc(64 * sizeof(struct pinfo));
  if (procs == 0) {
    fprintf(2, "top: out of memory\n");
    exit(1);
  }

  for (int f = 0; f < frames; f++) {
    struct schedstats st;
    getschedstats(&st);
    int n = getprocinfo(procs, 64);
    int total_procs = getprocs();

    uint total_rtime = 0;
    for (int i = 0; i < n; i++)
      total_rtime += procs[i].rtime;

    if (clear_screen)
      printf("\033[2J\033[H");

    printf("\033[1;36m+------------------------------------------------------------------------------+\033[0m\n");
    printf("\033[1;36m|  xv6-Pro LIVE KERNEL MONITOR (top)   Frame %d/%d", f + 1, frames);
    printf("   Uptime: %u ticks      |\033[0m\n", st.ticks);
    printf("\033[1;36m+------------------------------------------------------------------------------+\033[0m\n");
    printf("  Scheduler: \033[1;32m%s\033[0m   Active Procs: \033[1m%d\033[0m   Total CSW: \033[1m%u\033[0m   MLFQ Boosts: %u\n\n",
           policy_label(st.policy), total_procs, st.total_csw, st.mlfq_boosts);

    printf("\033[1m  PID PPID STATE    PRIO  Q  MEM(KB)  RUN  WAIT  CSW  SYSC  CPU BAR       NAME\033[0m\n");
    printf("  ------------------------------------------------------------------------------\n");

    for (int i = 0; i < n; i++) {
      struct pinfo *p = &procs[i];
      printf("  ");
      print_pad_uint((uint)p->pid, 3);
      printf(" ");
      print_pad_uint((uint)p->ppid, 4);
      printf(" ");
      print_state_colored(p->state);
      printf(" ");
      print_pad_uint((uint)p->priority, 4);
      printf("  %d  ", p->queue);
      print_pad_uint((uint)(p->sz / 1024), 7);
      printf(" ");
      print_pad_uint(p->rtime, 4);
      printf(" ");
      print_pad_uint(p->wtime, 5);
      printf(" ");
      print_pad_uint(p->csw, 4);
      printf(" ");
      print_pad_uint(p->syscalls, 5);
      printf("  ");
      print_bar(p->rtime, total_rtime > 0 ? total_rtime : 1, 10);
      printf("  ");
      print_pad_str(p->name, 12);
      printf("\n");
    }
    printf("\n");

    if (f + 1 < frames)
      pause(10);
  }

  free(procs);
  exit(0);
}
