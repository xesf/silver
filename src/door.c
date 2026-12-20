/*
 * door.c - the scene's doors (door.h).
 */

#include "door.h"
#include "level.h"
#include "object.h"
#include "script.h"

#define DOOR_LETTERS 8              /* 0x0053B6D8: A to H */

static u32 s_entry;                 /* 0x00691668: the scene's entry */
static unsigned s_ticks;
static int s_cleared;

/* A door's flags word in the scene's entry, or NULL. */
static u8 *flags_word(int letter)
{
    return s_entry != 0 && letter >= 0 && letter < DOOR_LETTERS
               ? script_memory(s_entry + SCENE_ENTRY_DOORS + 4 * (u32)letter, 4)
               : NULL;
}

static void set_flags(int letter, int flags)
{
    u8 *p = flags_word(letter);

    if (p != NULL) {
        wr_u32(p, (u32)flags);
    }
}

/* silver.exe 0x0053B6D8 doors_unclear, 0x0053C94C (its last part) */
void door_enter_scene(u32 entry, int letter)
{
    int i;

    s_entry = entry;
    for (i = 0; i < DOOR_LETTERS; i++) {
        set_flags(i, door_flags(i) & ~DOOR_CLEARED);
    }
    if (letter >= 0 && letter < DOOR_LETTERS) {
        set_flags(letter, door_flags(letter) | DOOR_CLEARED);
    }
    s_ticks = 0;
    s_cleared = 0;
}

/* silver.exe 0x0053B63C doors_clear */
static void clear_all(void)
{
    int i;

    for (i = 0; i < DOOR_LETTERS; i++) {
        if (!(door_flags(i) & DOOR_STAYS)) {
            set_flags(i, door_flags(i) | DOOR_CLEARED);
        }
    }
}

/* silver.exe 0x0053B488 door_clear_tick, the part done */
void door_tick(void)
{
    s_ticks++;
    if (s_ticks % DOOR_CLEAR_TICKS != 0 || s_cleared) {
        return;
    }
    if (object_enemy_count() == 0) {
        clear_all();
        s_cleared = 1;
    }
}

int door_flags(int letter)
{
    const u8 *p = flags_word(letter);

    return p != NULL ? (int)rd_u32(p) : 0;
}

/* silver.exe 0x0053AAB4 door_use */
int door_use(const struct scenemap_door *door)
{
    int flags = door_flags(door->letter);

    if (flags & DOOR_SECRET) {
        return 0;
    }
    if ((flags & DOOR_LOCKED) && (flags & DOOR_CLEARED)) {
        slv_log("door %c: locked; keys are not done\n", 'A' + door->letter);
    }
    return !(flags & DOOR_LOCKED) && (flags & DOOR_CLEARED);
}
