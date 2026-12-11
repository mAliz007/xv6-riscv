#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"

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
print_event_badge(int type)
{
  switch (type) {
  case EV_ALLOC:
    printf("\033[1;36mALLOC \033[0m");
    break;
  case EV_FORK:
    printf("\033[1;32mFORK  \033[0m");
    break;
  case EV_EXEC:
    printf("\033[1;35mEXEC  \033[0m");
    break;
  case EV_RUN:
    printf("\033[1;34m1ST_RN\033[0m");
    break;
  case EV_SLEEP:
    printf("\033[33mSLEEP \033[0m");
    break;
  case EV_WAKE:
    printf("\033[32mWAKE  \033[0m");
    break;
  case EV_EXIT:
    printf("\033[1;31mEXIT  \033[0m");
    break;
  case EV_SCHED:
    printf("\033[1;33mSCHED \033[0m");
    break;
  default:
    printf("OTHER ");
    break;
  }
}

static void
print_detail(struct pevent *e)
{
  switch (e->type) {
  case EV_FORK:
    printf("parent_pid=%d", e->detail);
    break;
  case EV_RUN:
    printf("cpu=%d", e->detail);
    break;
  case EV_EXIT:
    printf("status=%d", e->detail);
    break;
  case EV_SCHED:
    printf("val=%d", e->detail);
    break;
  default:
    printf("-");
    break;
  }
}

int
main(int argc, char *argv[])
{
  int filter_pid = -1;
  if (argc >= 2)
    filter_pid = atoi(argv[1]);

  struct pevent *evs = malloc(MAX_EVENTS * sizeof(struct pevent));
  if (evs == 0) {
    fprintf(2, "lifecycle: out of memory\n");
    exit(1);
  }

  int n = getevents(evs, MAX_EVENTS);
  if (n < 0) {
    fprintf(2, "lifecycle: getevents failed\n");
    free(evs);
    exit(1);
  }

  printf("\n\033[1;36m=== xv6-Pro Process Lifecycle Flight Recorder (last %d events) ===\033[0m\n",
         n);
  if (filter_pid >= 0)
    printf("  Filter: PID %d\n", filter_pid);
  printf("\033[1m  TICK    PID   EVENT   NAME            DETAIL\033[0m\n");
  printf("  ----------------------------------------------------------\n");

  int shown = 0;
  for (int i = 0; i < n; i++) {
    if (filter_pid >= 0 && evs[i].pid != filter_pid)
      continue;
    printf("  ");
    print_pad_uint(evs[i].tick, 6);
    printf("  ");
    print_pad_uint((uint)evs[i].pid, 4);
    printf("  ");
    print_event_badge(evs[i].type);
    printf("  ");
    print_pad_str(evs[i].name, 16);
    print_detail(&evs[i]);
    printf("\n");
    shown++;
  }

  if (shown == 0)
    printf("  (no matching events)\n");
  printf("\n");

  free(evs);
  exit(0);
}
