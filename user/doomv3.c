#include "kernel/types.h"
#include "user/user.h"

int
main(void)
{
  char *argv[] = {"doom", "-mode", "v3", 0};
  exec("doom", argv);
  fprintf(2, "doomv3: exec doom failed\n");
  exit(1);
}
