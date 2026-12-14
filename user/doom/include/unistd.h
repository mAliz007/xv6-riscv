#ifndef _XV6_UNISTD_H
#define _XV6_UNISTD_H

#include <stddef.h>
#include <sys/types.h>

#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 1

int read(int fd, void *buf, int count);
int write(int fd, const void *buf, int count);
int close(int fd);
int unlink(const char *pathname);
int lseek(int fd, int offset, int whence);
int isatty(int fd);
int access(const char *pathname, int mode);
unsigned int sleep(unsigned int seconds);
int usleep(unsigned int usec);

#endif
