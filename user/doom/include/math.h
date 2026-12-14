#ifndef _XV6_MATH_H
#define _XV6_MATH_H

static inline double fabs(double x) { return x < 0.0 ? -x : x; }
static inline float fabsf(float x) { return x < 0.0f ? -x : x; }

#endif
