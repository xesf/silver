/*
 * banks.c - the loaded sprite banks (banks.h).
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "banks.h"
#include "script.h"
#include "util.h"   /* slv_log */

#define BANK_NAME_SIZE 10   /* silver.exe keeps 10 bytes a name (0x005D6FA0) */
#define BANK_LIST_MAX 256   /* names in one list, at most */

static struct sprite_bank s_banks[BANKS_MAX];
static char s_names[BANKS_MAX][BANK_NAME_SIZE];
static int s_loaded[BANKS_MAX];

/* silver.exe 0x0044A4B0 sprbank_find: the id whose name slot matches, or -1. Free
 * slots are compared too, with their empty name: an empty name (the
 * padding sprites.sct's list ends on) finds a free slot and loads
 * nothing. */
static int find(const char *name)
{
    int id;

    for (id = 0; id < BANKS_MAX; id++) {
        if (strncasecmp(s_names[id], name, BANK_NAME_SIZE) == 0) {
            return id;
        }
    }
    return -1;
}

/* silver.exe 0x0044AAAC sprbank_load_by_name */
int banks_load(const char *name)
{
    struct sprite_bank bank;
    int id = find(name);

    if (id >= 0) {
        return id;
    }
    if (!sprite_bank_load(&bank, name)) {
        slv_log("sprite bank %s: cannot load\n", name);
        return -1;
    }
    id = bank.id;
    if (id < 0 || id >= BANKS_MAX || s_loaded[id] || s_names[id][0] != 0) {
        slv_log("sprite bank %s: id %d out of range or taken\n", name, id);
        sprite_bank_free(&bank);
        return -1;
    }
    s_banks[id] = bank;
    snprintf(s_names[id], sizeof(s_names[id]), "%s", name);
    s_loaded[id] = 1;
    return id;
}

const struct sprite_bank *banks_get(int id)
{
    return id >= 0 && id < BANKS_MAX && s_loaded[id] ? &s_banks[id] : NULL;
}

void banks_free_all(void)
{
    int id;

    for (id = 0; id < BANKS_MAX; id++) {
        if (s_loaded[id]) {
            sprite_bank_free(&s_banks[id]);
            s_loaded[id] = 0;
        }
        s_names[id][0] = 0;
    }
}

/* SCRIPT_NATIVE_LOAD_BANKS: loads each bank of a NULL ended list of
 * names (sprites.sct). A name starting with '.' also sets the bank's
 * second word to 3; no list of the game has one, so it is not done.
 * silver.exe 0x0044A518 native_load_banks */
static s32 native_load_banks(s32 list, s32 b, s32 c, s32 d)
{
    int i;

    (void)b;
    (void)c;
    (void)d;
    for (i = 0; list != 0 && i < BANK_LIST_MAX; i++) {
        const u8 *entry = script_memory((u32)list + 4 * (u32)i, 4);
        const char *name;

        if (entry == NULL || rd_u32(entry) == 0) {
            break;
        }
        name = script_string(rd_u32(entry));
        if (name == NULL) {
            slv_log("sprite bank list: name %d outside the scripts\n", i);
            break;
        }
        if (name[0] == '.') {
            slv_log("sprite bank list: %s, a '.' name, is not done yet\n", name);
            name++;
        }
        banks_load(name);
    }
    return 0;
}

void banks_init_natives(void)
{
    script_set_native(SCRIPT_NATIVE_LOAD_BANKS, native_load_banks);
}
