/*
 * control.c - who commands the heroes (control.h).
 */

#include "control.h"
#include "script.h"

#define NATIVE_CONTROL_MODE 118     /* 0x004B69B0 */
#define NATIVE_CONTROL_SET 273      /* 0x004B6904 */

static int s_mode = CONTROL_USER;   /* 0x00565BD8 */

void control_reset(void)
{
    s_mode = CONTROL_USER;
}

int control_mode(void)
{
    return s_mode;
}

/* silver.exe 0x004B6904 control_set, the part done. */
void control_set(int mode)
{
    s_mode = mode;
}

static s32 native_control_mode(s32 a, s32 b, s32 c, s32 d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return s_mode;
}

static s32 native_control_set(s32 mode, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    control_set((int)mode);
    return 0;
}

void control_init_natives(void)
{
    script_set_native(NATIVE_CONTROL_MODE, native_control_mode);
    script_set_native(NATIVE_CONTROL_SET, native_control_set);
}
