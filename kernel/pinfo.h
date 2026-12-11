#ifndef PINFO_H
#define PINFO_H

// Scheduler policies
#define SCHED_RR   0 // Round-Robin (stock xv6)
#define SCHED_PRIO 1 // Priority scheduling with aging
#define SCHED_MLFQ 2 // Multi-Level Feedback Queue (3 queues)

#define MLFQ_LEVELS 3
#define PRIO_MIN    0  // Highest priority
#define PRIO_MAX    20 // Lowest priority
#define PRIO_DEF    10 // Default priority

// Process lifecycle event types (flight recorder)
#define EV_ALLOC 1
#define EV_FORK  2
#define EV_EXEC  3
#define EV_RUN   4
#define EV_SLEEP 5
#define EV_WAKE  6
#define EV_EXIT  7
#define EV_SCHED 8

#define MAX_EVENTS 96

// Per-process telemetry returned by getprocinfo()
struct pinfo {
  int pid;
  int ppid;
  int state;
  char name[16];
  uint64 sz;
  int priority;
  int queue;      // MLFQ level (0 = highest, 2 = lowest)
  uint ctime;     // Creation tick
  uint first_run; // First scheduled tick (0 if never run)
  uint rtime;     // Total ticks spent RUNNING
  uint wtime;     // Total ticks spent RUNNABLE (waiting)
  uint stime;     // Total ticks spent SLEEPING
  uint csw;       // Context switch count
  uint syscalls;  // Total syscalls made by this process
};

// Lifecycle event record
struct pevent {
  uint tick;
  int pid;
  int type;
  int detail; // e.g., cpu id, exit status, or new queue
  char name[16];
};

// Global scheduler statistics
struct schedstats {
  int policy;
  uint ticks;
  uint total_csw;
  uint rr_switches;
  uint prio_switches;
  uint mlfq_switches;
  uint mlfq_boosts;
};

#endif
