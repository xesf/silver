/*
 * watcom.h - what Open Watcom's C library lacks of C99. The Windows 95/98
 * and MS-DOS builds include it before every source (wcc386 -fi).
 */

#ifndef SLV_WATCOM_H
#define SLV_WATCOM_H

#include <math.h>
#include <string.h>

/* Words of the old 16 bit compilers, still taken: the engine has
 * variables of these names. windows.h still uses them: its backend
 * defines SLV_KEEP_NEAR. */
#ifndef SLV_KEEP_NEAR
#define near  near_
#define far   far_
#define huge  huge_
#define interrupt interrupt_
#endif

#define strcasecmp(a, b)     stricmp(a, b)
#define strncasecmp(a, b, n) strnicmp(a, b, n)

#define sinf(x)      ((float)sin(x))
#define cosf(x)      ((float)cos(x))
#define tanf(x)      ((float)tan(x))
#define asinf(x)     ((float)asin(x))
#define acosf(x)     ((float)acos(x))
#define atanf(x)     ((float)atan(x))
#define atan2f(y, x) ((float)atan2(y, x))
#define sqrtf(x)     ((float)sqrt(x))
#define fabsf(x)     ((float)fabs(x))
#define floorf(x)    ((float)floor(x))
#define ceilf(x)     ((float)ceil(x))
#define fmodf(x, y)  ((float)fmod(x, y))
#define powf(x, y)   ((float)pow(x, y))

/* Halves away from zero, as in C99. */
static double watcom_round(double x) { return x < 0 ? ceil(x - 0.5) : floor(x + 0.5); }
#define round(x)     watcom_round(x)
#define roundf(x)    ((float)watcom_round(x))
#define lround(x)    ((long)watcom_round(x))
#define lroundf(x)   ((long)watcom_round(x))

#endif /* SLV_WATCOM_H */
