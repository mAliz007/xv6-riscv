# Custom GDB helper commands for xv6-Pro live kernel demonstrations
# Automatically loaded via .gdbinit when running `make qemu-gdb`

define dump-procs
  printf "\n=== xv6-Pro Kernel Process Table ===\n"
  printf "SLOT  PID  STATE  PRIO  Q  RTIME  WTIME  CSW   NAME\n"
  printf "--------------------------------------------------------\n"
  set $i = 0
  while $i < 64
    if proc[$i].state != 0
      printf "%4d  %3d  %5d  %4d  %1d  %5u  %5u  %4u  %s\n", \
        $i, proc[$i].pid, proc[$i].state, proc[$i].priority, \
        proc[$i].queue, proc[$i].rtime, proc[$i].wtime, \
        proc[$i].csw, proc[$i].name
    end
    set $i = $i + 1
  end
  printf "Active scheduler policy: %d (0=RR, 1=PRIO, 2=MLFQ) | ticks=%u\n\n", sched_policy, ticks
end
document dump-procs
Print a live formatted table of all non-UNUSED processes in kernel memory.
end

define dump-trapframe
  set $c = &cpus[$tp]
  if $c->proc == 0
    printf "CPU %d is currently idle (no running process).\n", $tp
  else
    set $p = $c->proc
    printf "\n=== Current Process on CPU %d ===\n", $tp
    printf "PID: %d | Name: %s | State: %d | sz: 0x%lx\n", $p->pid, $p->name, $p->state, $p->sz
    printf "Trapframe @ %p:\n", $p->trapframe
    printf "  epc = 0x%lx  sp = 0x%lx  ra = 0x%lx\n", $p->trapframe->epc, $p->trapframe->sp, $p->trapframe->ra
    printf "  a7 (syscall#) = %ld  a0 = 0x%lx  a1 = 0x%lx\n\n", $p->trapframe->a7, $p->trapframe->a0, $p->trapframe->a1
  end
end
document dump-trapframe
Inspect the running process and its trapframe registers on the current CPU.
end

define trace-boot
  b _entry
  b start
  b main
  b userinit
  b scheduler
  b forkret
  b syscall
  printf "\nBreakpoints set across the entire xv6 boot & syscall path:\n"
  printf "  _entry -> start -> main -> userinit -> scheduler -> forkret -> syscall\n"
  printf "Type 'c' (continue) to step from stage to stage!\n\n"
end
document trace-boot
Set breakpoints at every major milestone of the xv6 boot sequence and syscall entry.
end

printf "\n[xv6-Pro GDB] Custom commands loaded: dump-procs, dump-trapframe, trace-boot\n\n"
