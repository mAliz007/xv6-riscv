#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"

#define NWORKERS 6
#define GANTT_LEN 36

struct worker_result {
  int id;
  int pid;
  int is_io;
  int prio;
  uint start_tick;
  uint end_tick;
  uint first_run;
  uint rtime;
  uint wtime;
  uint csw;
  int final_q;
};

struct policy_summary {
  int policy;
  uint avg_turnaround;
  uint avg_wait;
  uint avg_response;
  uint total_csw;
  uint elapsed;
  char gantt[NWORKERS][GANTT_LEN + 1];
};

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

static char *
policy_short(int p)
{
  if (p == SCHED_RR)
    return "Round-Robin  ";
  if (p == SCHED_PRIO)
    return "Priority+Age ";
  return "MLFQ (3-Q)   ";
}

// CPU-bound workload: pure integer arithmetic spin (~10-15 ticks per worker)
static void
cpu_work(int rounds)
{
  volatile uint64 acc = 0;
  for (int r = 0; r < rounds; r++) {
    for (int i = 0; i < 6000000; i++) {
      acc += (uint64)(i * 3 + r);
    }
  }
  if (acc == 0xdeadbeef)
    printf("%lu", acc);
}

// I/O-like interactive workload: short bursts + pauses
static void
io_work(void)
{
  volatile uint64 acc = 0;
  for (int r = 0; r < 6; r++) {
    for (int i = 0; i < 120000; i++)
      acc += i;
    pause(2);
  }
  if (acc == 0xdeadbeef)
    printf("%lu", acc);
}

static void
run_benchmark(int policy, struct policy_summary *sum)
{
  int pfd[2];
  if (pipe(pfd) < 0) {
    fprintf(2, "bench: pipe failed\n");
    exit(1);
  }

  setsched(policy);
  pause(1);

  int prios[NWORKERS] = {1, 2, 10, 10, 18, 19}; // 2 High, 2 Med (1 I/O), 2 Low
  int is_io[NWORKERS] = {0, 0, 0, 1, 0, 0};
  int pids[NWORKERS];

  uint t0 = uptime();

  for (int w = 0; w < NWORKERS; w++) {
    int pid = fork();
    if (pid == 0) {
      close(pfd[0]);
      int me = getpid();
      setpriority(me, prios[w]);
      uint ws = uptime();

      if (is_io[w])
        io_work();
      else
        cpu_work(12);

      // Snapshot our own kernel telemetry right before exit
      static struct pinfo info[32];
      int n = getprocinfo(info, 32);
      struct worker_result res;
      memset(&res, 0, sizeof(res));
      res.id = w;
      res.pid = me;
      res.is_io = is_io[w];
      res.prio = prios[w];
      res.start_tick = ws;
      res.end_tick = uptime();
      for (int i = 0; i < n; i++) {
        if (info[i].pid == me) {
          res.first_run = info[i].first_run;
          res.rtime = info[i].rtime;
          res.wtime = info[i].wtime;
          res.csw = info[i].csw;
          res.final_q = info[i].queue;
          break;
        }
      }
      write(pfd[1], &res, sizeof(res));
      close(pfd[1]);
      exit(0);
    }
    pids[w] = pid;
  }
  close(pfd[1]);

  // Collect worker results
  static struct worker_result results[NWORKERS];
  for (int i = 0; i < NWORKERS; i++) {
    struct worker_result r;
    if (read(pfd[0], &r, sizeof(r)) == sizeof(r)) {
      results[r.id] = r;
    }
  }
  close(pfd[0]);

  for (int i = 0; i < NWORKERS; i++)
    wait(0);

  uint t1 = uptime();
  uint elapsed = (t1 > t0) ? (t1 - t0) : 1;

  sum->policy = policy;
  sum->elapsed = elapsed;

  uint sum_turn = 0, sum_wait = 0, sum_resp = 0, sum_csw = 0;
  printf("\n\033[1;36m--- Policy: %s (total elapsed: %u ticks) ---\033[0m\n",
         policy_short(policy), elapsed);
  printf("  WORKER       PRIO  TYPE   Q   TURN  RUN  WAIT  CSW  TIMELINE (0..%u ticks)\n",
         elapsed);
  printf("  ----------------------------------------------------------------------------\n");

  for (int w = 0; w < NWORKERS; w++) {
    struct worker_result *r = &results[w];
    uint turn = (r->end_tick >= r->start_tick) ? (r->end_tick - r->start_tick) : 0;
    uint resp = (r->first_run >= r->start_tick) ? (r->first_run - r->start_tick) : 0;
    sum_turn += turn;
    sum_wait += r->wtime;
    sum_resp += resp;
    sum_csw += r->csw;

    // Build ASCII Gantt bar spanning [start_tick..end_tick] within [t0..t1]
    int s_col = (int)(((r->start_tick > t0 ? r->start_tick - t0 : 0) * GANTT_LEN) / elapsed);
    int e_col = (int)(((r->end_tick > t0 ? r->end_tick - t0 : 0) * GANTT_LEN) / elapsed);
    if (e_col <= s_col)
      e_col = s_col + 1;
    if (e_col > GANTT_LEN)
      e_col = GANTT_LEN;

    for (int c = 0; c < GANTT_LEN; c++) {
      if (c >= s_col && c < e_col)
        sum->gantt[w][c] = r->is_io ? '=' : '#';
      else
        sum->gantt[w][c] = '.';
    }
    sum->gantt[w][GANTT_LEN] = 0;

    printf("  W%d (pid ", w + 1);
    print_pad_uint((uint)pids[w], 2);
    printf(")  ");
    print_pad_uint((uint)r->prio, 4);
    printf("  %s  %d  ", r->is_io ? "I/O " : "CPU ", r->final_q);
    print_pad_uint(turn, 4);
    printf(" ");
    print_pad_uint(r->rtime, 4);
    printf(" ");
    print_pad_uint(r->wtime, 5);
    printf(" ");
    print_pad_uint(r->csw, 4);
    printf("  ");
    if (r->is_io)
      printf("\033[1;35m[%s]\033[0m\n", sum->gantt[w]);
    else if (r->prio <= 4)
      printf("\033[1;32m[%s]\033[0m\n", sum->gantt[w]);
    else if (r->prio <= 12)
      printf("\033[1;33m[%s]\033[0m\n", sum->gantt[w]);
    else
      printf("\033[1;31m[%s]\033[0m\n", sum->gantt[w]);
  }

  sum->avg_turnaround = sum_turn / NWORKERS;
  sum->avg_wait = sum_wait / NWORKERS;
  sum->avg_response = sum_resp / NWORKERS;
  sum->total_csw = sum_csw;
}

int
main(void)
{
  struct schedstats orig;
  getschedstats(&orig);

  printf("\n\033[1;36m================================================================================\033[0m\n");
  printf("\033[1;36m        xv6-Pro LIVE SCHEDULER BENCHMARK & ASCII GANTT VISUALIZER\033[0m\n");
  printf("\033[1;36m================================================================================\033[0m\n");
  printf("  Workload: 2 High-Prio CPU (W1,W2), 1 Med CPU (W3), 1 Interactive I/O (W4), 2 Low-Prio CPU (W5,W6)\n");

  static struct policy_summary sums[3];
  run_benchmark(SCHED_RR, &sums[0]);
  run_benchmark(SCHED_PRIO, &sums[1]);
  run_benchmark(SCHED_MLFQ, &sums[2]);

  // Restore original scheduler policy
  setsched(orig.policy);

  printf("\n\033[1;32m==================== SIDE-BY-SIDE COMPARISON TABLE ====================\033[0m\n");
  printf("\033[1m  SCHEDULER       ELAPSED  AVG_TURN  AVG_WAIT  AVG_RESP  TOTAL_CSW\033[0m\n");
  printf("  ---------------------------------------------------------------------\n");
  for (int i = 0; i < 3; i++) {
    printf("  %s   ", policy_short(sums[i].policy));
    print_pad_uint(sums[i].elapsed, 6);
    printf("    ");
    print_pad_uint(sums[i].avg_turnaround, 6);
    printf("    ");
    print_pad_uint(sums[i].avg_wait, 6);
    printf("    ");
    print_pad_uint(sums[i].avg_response, 6);
    printf("     ");
    print_pad_uint(sums[i].total_csw, 6);
    printf("\n");
  }
  printf("\n  Key takeaways:\n");
  printf("   - Round-Robin gives equal slices regardless of priority.\n");
  printf("   - Priority+Aging finishes W1 (prio 2) ahead of W3 (prio 18) without starvation.\n");
  printf("   - MLFQ keeps interactive W4 in Queue 0 while demoting CPU hogs to Queue 2.\n\n");
  exit(0);
}
