#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"

static void
pass(const char *msg)
{
  printf("  \033[1;32m[PASS]\033[0m %s\n", msg);
}

static void
fail(const char *msg)
{
  printf("  \033[1;31m[FAIL]\033[0m %s\n", msg);
  exit(1);
}

int
main(void)
{
  printf("\n\033[1;36m==========================================\033[0m\n");
  printf("\033[1;36m   xv6-Pro Custom Kernel Verification\033[0m\n");
  printf("\033[1;36m==========================================\033[0m\n\n");

  // 1. Test Activity 7: getprocs()
  int before = getprocs();
  if (before < 2)
    fail("getprocs() returned unexpectedly low count");

  int pid = fork();
  if (pid == 0) {
    pause(5);
    exit(0);
  }
  int during = getprocs();
  wait(0);
  int after = getprocs();
  printf("  getprocs(): before=%d, with child=%d, after wait=%d\n", before,
         during, after);
  if (during == before + 1 && after == before)
    pass("Activity 7: getprocs() accurately tracks active processes");
  else
    fail("Activity 7: getprocs() count mismatch");

  // 2. Test Activity 8: getprocinfo()
  struct pinfo table[32];
  int n = getprocinfo(table, 32);
  int found_self = 0;
  int me = getpid();
  for (int i = 0; i < n; i++) {
    if (table[i].pid == me) {
      found_self = 1;
      printf("  self telemetry: pid=%d name=%s prio=%d q=%d syscalls=%u\n",
             table[i].pid, table[i].name, table[i].priority, table[i].queue,
             table[i].syscalls);
    }
  }
  if (n > 0 && found_self)
    pass("Activity 8: getprocinfo() copies live telemetry via copyout()");
  else
    fail("Activity 8: getprocinfo() did not find current process");

  // 3. Test Activity 9: trace()
  if (trace(0) == 0)
    pass("Activity 9: trace() syscall wired & callable (run `trace all ls` for live output)");
  else
    fail("Activity 9: trace() returned error");

  // 4. Test Activity 10: getevents()
  struct pevent evs[32];
  int nev = getevents(evs, 32);
  printf("  flight recorder: retrieved %d recent kernel lifecycle events\n", nev);
  if (nev > 0)
    pass("Activity 10: getevents() returns instrumented lifecycle events");
  else
    fail("Activity 10: getevents() returned 0 events");

  // 5. Test Activity 11: setpriority(), setsched(), getschedstats()
  if (setpriority(me, 3) != 0)
    fail("Activity 11: setpriority() failed");
  if (setpriority(me, 99) == 0)
    fail("Activity 11: setpriority() should reject out-of-range priority");
  setpriority(me, PRIO_DEF);

  struct schedstats st;
  getschedstats(&st);
  int orig = st.policy;
  if (setsched(SCHED_PRIO) != 0 || setsched(SCHED_MLFQ) != 0 ||
      setsched(orig) != 0)
    fail("Activity 11: setsched() live policy switch failed");
  if (setsched(42) == 0)
    fail("Activity 11: setsched() should reject invalid policy");
  pass("Activity 11: setpriority() & live setsched(RR/PRIO/MLFQ) verified");

  printf("\n\033[1;32mALL KERNEL SYSCALL & SCHEDULER CHECKS PASSED!\033[0m\n\n");
  exit(0);
}
