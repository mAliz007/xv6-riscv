#ifndef _XV6_SYS_STAT_H
#define _XV6_SYS_STAT_H

#include <sys/types.h>

struct stat {
  int dev;
  unsigned int ino;
  short type;
  short nlink;
  uint64_t size;
};

int mkdir(const char *pathname, ...);
int stat(const char *pathname, struct stat *statbuf);
int fstat(int fd, struct stat *statbuf);

#endif
