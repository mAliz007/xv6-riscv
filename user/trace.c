#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if (argc < 3) {
    fprintf(2, "\033[1;36mUsage:\033[0m trace <mask|all> <command> [args...]\n");
    fprintf(2, "  Example: trace all echo hello\n");
    fprintf(2, "  Example: trace 32 grep xv6 README   (bit 5 = SYS_read)\n");
    exit(1);
  }

  int mask;
  if (strcmp(argv[1], "all") == 0) {
    mask = 0x7fffffff;
  } else {
    mask = atoi(argv[1]);
  }

  if (trace(mask) < 0) {
    fprintf(2, "trace: failed\n");
    exit(1);
  }

  exec(argv[2], &argv[2]);
  fprintf(2, "trace: exec %s failed\n", argv[2]);
  exit(1);
}
