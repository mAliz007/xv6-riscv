#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

// Activity 7: Return number of active (non-UNUSED) processes.
uint64
sys_getprocs(void)
{
  return getprocs();
}

// Activity 8: Copy per-process telemetry array to user space.
uint64
sys_getprocinfo(void)
{
  uint64 addr;
  int max;

  argaddr(0, &addr);
  argint(1, &max);
  return getprocinfo(addr, max);
}

// Activity 9: Enable per-process syscall tracing with bitmask.
uint64
sys_trace(void)
{
  int mask;
  argint(0, &mask);
  myproc()->trace_mask = mask;
  return 0;
}

// Activity 10: Copy recent process lifecycle events to user space.
uint64
sys_getevents(void)
{
  uint64 addr;
  int max;

  argaddr(0, &addr);
  argint(1, &max);
  return getevents(addr, max);
}

// Activity 11: Set scheduling priority (0=highest..20=lowest) for a PID.
uint64
sys_setpriority(void)
{
  int pid, prio;
  argint(0, &pid);
  argint(1, &prio);
  return setpriority(pid, prio);
}

// Activity 11: Live-switch active CPU scheduler policy (RR/PRIO/MLFQ).
uint64
sys_setsched(void)
{
  int policy;
  argint(0, &policy);
  return setsched(policy);
}

// Activity 11/12: Copy global scheduler statistics to user space.
uint64
sys_getschedstats(void)
{
  uint64 addr;
  argaddr(0, &addr);
  return getschedstats(addr);
}

// Toggle raw non-blocking console input mode (for interactive apps like DOOM).
uint64
sys_setraw(void)
{
  int on;
  argint(0, &on);
  consolesetraw(on);
  return 0;
}

// High-resolution millisecond timer from RISC-V 10MHz hardware clock.
uint64
sys_getms(void)
{
  return r_time() / 10000;
}

// Present a 320x200 XRGB8888 frame to QEMU's native ramfb framebuffer.
uint64
sys_fbpresent(void)
{
  uint64 addr;
  argaddr(0, &addr);
  return ramfb_present(addr);
}

// Stream 22050Hz stereo S16 PCM audio to VirtIO-Sound device.
uint64
sys_sndwrite(void)
{
  uint64 addr;
  int len;
  argaddr(0, &addr);
  argint(1, &len);
  return virtio_snd_write(addr, len);
}
