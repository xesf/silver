/*
 * door.c - the scene's doors (door.h).
 */

#include "door.h"
#include "object.h"

#define DOOR_LETTERS 16

static int s_flags[DOOR_LETTERS];
static unsigned s_ticks;
static int s_cleared;

/* silver.exe 0x0053B6D8 doors_unclear, 0x0053C94C (its last part) */
void door_enter_scene(int letter)
{
    int i;

    for (i = 0; i < DOOR_LETTERS; i++) {
        s_flags[i] &= ~DOOR_CLEARED;
    }
    if (letter >= 0 && letter < DOOR_LETTERS) {
        s_flags[letter] |= DOOR_CLEARED;
    }
    s_ticks = 0;
    s_cleared = 0;
}

/* silver.exe 0x0053B63C doors_clear */
static void clear_all(void)
{
    int i;

    for (i = 0; i < DOOR_LETTERS; i++) {
        if (!(s_flags[i] & DOOR_STAYS)) {
            s_flags[i] |= DOOR_CLEARED;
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
    return letter >= 0 && letter < DOOR_LETTERS ? s_flags[letter] : 0;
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
