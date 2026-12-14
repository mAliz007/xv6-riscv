#ifndef _XV6_ASSERT_H
#define _XV6_ASSERT_H
#include <stdio.h>
#include <stdlib.h>
#define assert(expr) do { if (!(expr)) { fprintf(stderr, "assert failed: %s:%d\n", __FILE__, __LINE__); exit(1); } } while (0)
#endif
