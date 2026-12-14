#include "kernel/types.h"
#include "user/user.h"

int
main(void)
{
  char *argv[] = {"doom", "-mode", "v2", 0};
  exec("doom", argv);
  fprintf(2, "doomv2: exec doom failed\n");
  exit(1);
}
