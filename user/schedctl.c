#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"

static char *
policy_name(int p)
{
  if (p == SCHED_RR)
    return "Round-Robin (Stock)";
  if (p == SCHED_PRIO)
    return "Priority + Aging";
  if (p == SCHED_MLFQ)
    return "MLFQ (3-Level Feedback Queue)";
  return "Unknown";
}

static void
print_status(void)
{
  struct schedstats st;
  if (getschedstats(&st) < 0) {
    fprintf(2, "schedctl: getschedstats failed\n");
    exit(1);
  }
  printf("\n\033[1;36m=== xv6-Pro Scheduler Control ===\033[0m\n");
  printf("  Active Policy : \033[1;32m%s\033[0m (id=%d)\n", policy_name(st.policy),
         st.policy);
  printf("  System Ticks  : %u\n", st.ticks);
  printf("  Total Switches: %u\n", st.total_csw);
  printf("    RR Switches : %u\n", st.rr_switches);
  printf("    PRIO Switch : %u\n", st.prio_switches);
  printf("    MLFQ Switch : %u (priority boosts: %u)\n\n", st.mlfq_switches,
         st.mlfq_boosts);
}

int
main(int argc, char *argv[])
{
  if (argc < 2 || strcmp(argv[1], "status") == 0) {
    print_status();
    exit(0);
  }

  if (strcmp(argv[1], "rr") == 0) {
    setsched(SCHED_RR);
    printf("\033[1;32m[OK]\033[0m Switched live scheduler -> \033[1mRound-Robin\033[0m\n");
    exit(0);
  }

  if (strcmp(argv[1], "prio") == 0) {
    setsched(SCHED_PRIO);
    printf("\033[1;32m[OK]\033[0m Switched live scheduler -> \033[1mPriority + Aging\033[0m\n");
    exit(0);
  }

  if (strcmp(argv[1], "mlfq") == 0) {
    setsched(SCHED_MLFQ);
    printf("\033[1;32m[OK]\033[0m Switched live scheduler -> \033[1mMLFQ (3-Queue)\033[0m\n");
    exit(0);
  }

  if (strcmp(argv[1], "setprio") == 0 && argc == 4) {
    int pid = atoi(argv[2]);
    int prio = atoi(argv[3]);
    if (setpriority(pid, prio) < 0) {
      fprintf(2, "\033[31m[ERR]\033[0m setpriority(%d, %d) failed (valid prio: 0..20)\n",
              pid, prio);
      exit(1);
    }
    printf("\033[1;32m[OK]\033[0m Set PID %d priority -> %d\n", pid, prio);
    exit(0);
  }

  fprintf(2, "\033[1;36mUsage:\033[0m\n");
  fprintf(2, "  schedctl status             - show active scheduler & stats\n");
  fprintf(2, "  schedctl rr                 - switch to Round-Robin\n");
  fprintf(2, "  schedctl prio               - switch to Priority + Aging\n");
  fprintf(2, "  schedctl mlfq               - switch to 3-level MLFQ\n");
  fprintf(2, "  schedctl setprio <pid> <p>  - set process priority (0=high..20=low)\n");
  exit(1);
}
