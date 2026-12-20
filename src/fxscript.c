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
#define NATIVE_CHARACTER_EFFECT 250     /* 0x004E74F0 */
#define NATIVE_SFX_PLAY 162             /* 0x00410E74 sfx_play */
#define SOUND_CHARACTER_EFFECT 0xE9     /* 0x004E7635 */
#define PART_80_EFFECT 0x134            /* the effect object it made */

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

/* silver.exe 0x004E74F0 (charfx.c): f250(character), the effect
 * 0x00592AD8's +0x20 names on the character (fxscript_new, its handle
 * kept at part +0x80's +0x134) and sound 0xE9 at its place. Ours plays
 * the sound; the effect is not done (none is kept). */
static s32 native_character_effect(s32 character, s32 b, s32 c, s32 d)
{
    const u8 *o = character != 0 ? script_memory((u32)character, OBJECT_SIZE) : NULL;
    u8 *part80;

    (void)b;
    (void)c;
    (void)d;
    if (o == NULL || rd_u32(o) != OBJECT_MAGIC) {
        slv_log("Missing 'OBJECT_IDENTIFIER' (f%d)\n", NATIVE_CHARACTER_EFFECT);
        return 0;
    }
    if ((part80 = script_memory(rd_u32(o + OBJECT_PART_80) + PART_80_EFFECT, 4)) != NULL) {
        wr_u32(part80, 0);
    }
    script_call(NATIVE_SFX_PLAY, SOUND_CHARACTER_EFFECT, 0, 0, (s32)(rd_u32(o + OBJECT_MODEL) + MODEL_POSITION));
    return 0;
}

void fxscript_init_natives(void)
{
    script_set_native(NATIVE_START, native_start);
    script_set_native(NATIVE_CHARACTER_EFFECT, native_character_effect);
}

void fxscript_free(void)
{
    script_set_native(NATIVE_START, NULL);
    script_set_native(NATIVE_CHARACTER_EFFECT, NULL);
}
