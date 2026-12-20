/*
 * fxscript.c - the scripted visual effects (fxscript.h).
 *
 * Engine function 246 (silver.exe 0x00437B60 fxscript_start) takes a
 * table of effect scripts, an index in it, a point (three ints, or 0)
 * and a character (or 0, checked as a character). 0x00437CE8
 * (fxscript_new) makes an effect object (the object identifier, +0x20
 * 0x20000000, its tick 0x00438180, the name at +0x24, the script
 * read from +0x70) that follows the character or stays at the point;
 * none when the character is neither a character nor a hero (+0x20 &
 * 0x82). Its result is the effect object. Ours checks the arguments and
 * gives 0: the effect scripts and their drawing are not done.
 */

#include "fxscript.h"
#include "object.h"
#include "script.h"

#define NATIVE_START 246                /* 0x00437B60 */

/* silver.exe 0x00437B60 fxscript_start: f246(table, index, &point,
 * character). */
static s32 native_start(s32 table, s32 index, s32 point, s32 character)
{
    const u8 *entry = table != 0 && index >= 0 ? script_memory((u32)table + 4u * (u32)index, 4) : NULL;
    const u8 *object = character != 0 ? script_memory((u32)character, OBJECT_SIZE) : NULL;
    static int s_told;

    if (character != 0 && (object == NULL || rd_u32(object) != OBJECT_MAGIC)) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_START);
        return 0;
    }
    if (entry == NULL) {
        slv_log("f%d: no effect %d\n", NATIVE_START, (int)index);
        return 0;
    }
    if (!s_told) {
        s_told = 1;
        slv_log("f%d: the effect scripts are not done\n", NATIVE_START);
    }
    (void)point;
    return 0;
}

void fxscript_init_natives(void)
{
    script_set_native(NATIVE_START, native_start);
}

void fxscript_free(void)
{
    script_set_native(NATIVE_START, NULL);
}
