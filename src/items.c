/*
 * items.c - the item table (items.h).
 */

#include <stdio.h>
#include <string.h>

#include "items.h"
#include "pie.h"
#include "script.h"
#include "text.h"

#define ITEMS_SCRIPT "chars/ITEMS/weapons.SCT"  /* 0x0057BCEC */
#define ITEM_END 0xFFFFFFFFu                    /* the first word of the entry after the last */
#define ITEMS_MAX 4096                          /* ours: a table without its end stops here */
#define ITEM_TOKENS "MENU"                      /* 0x00585E6C: the conversation of the names */
#define ITEM_NO_NAME "No Name"                  /* 0x00585E74 */

static struct script s_script;
static int s_loaded;
static struct text_file s_text;                 /* the global text the names come from */
static int s_text_loaded;

void items_free(void)
{
    if (s_loaded) {
        script_free(&s_script);
        s_loaded = 0;
    }
    if (s_text_loaded) {
        text_free(&s_text);
        s_text_loaded = 0;
    }
    script_set_variable(SCRIPT_VAR_ITEMS, 0);
    script_set_variable(SCRIPT_VAR_ITEM_COUNT, 0);
}

#define COST_GAIN_SCALE 6.0         /* 0x0057BD0C: a cost's first float becomes 1 / (it x this) */
#define COST_NEED_SCALE 100.0       /* 0x0057BD14: its second, it / this */

/* silver.exe 0x004464F0 items_load: each cost (ITEM_COST) scaled, a
 * gain each tick and the power a use needs (combat.c). Not done: it
 * stops on a weapon (+4 = 1) without its statistics (+0x50): "Weapon
 * '%s' Has No Weapon Stats". */
int items_load(void)
{
    u32 table;
    s32 count = 0;
    const u8 *entry;

    items_free();
    if (!script_load(&s_script, ITEMS_SCRIPT)) {
        slv_log("cannot load %s\n", ITEMS_SCRIPT);
        return 0;
    }
    s_loaded = 1;
    if (!script_run(&s_script, 0)) {
        return 0;
    }
    table = (u32)script_variable(SCRIPT_VAR_ITEMS);
    while (count < ITEMS_MAX
           && (entry = script_memory(table + (u32)count * ITEM_ENTRY, ITEM_ENTRY)) != NULL
           && rd_u32(entry + ITEM_PLACE) != ITEM_END) {
        u8 *cost = rd_u32(entry + ITEM_COST) != 0 ? script_memory(rd_u32(entry + ITEM_COST), 8) : NULL;

        if (cost != NULL) {
            wr_f32(cost, (float)(1.0 / (rd_f32(cost) * COST_GAIN_SCALE)));
            wr_f32(cost + 4, (float)(rd_f32(cost + 4) / COST_NEED_SCALE));
        }
        count++;
    }
    script_set_variable(SCRIPT_VAR_ITEM_COUNT, count);
    s_text_loaded = text_load(&s_text, TEXT_GLOBAL);
    return table != 0;
}

int items_count(void)
{
    return (int)script_variable(SCRIPT_VAR_ITEM_COUNT);
}

u32 items_entry(int index)
{
    if (index < 0 || index >= items_count()) {
        return 0;
    }
    return (u32)script_variable(SCRIPT_VAR_ITEMS) + (u32)index * ITEM_ENTRY;
}

int items_index(u32 entry)
{
    u32 table = (u32)script_variable(SCRIPT_VAR_ITEMS);
    int index;

    if (entry < table || (entry - table) % ITEM_ENTRY != 0) {
        return -1;
    }
    index = (int)((entry - table) / ITEM_ENTRY);
    return index < items_count() ? index : -1;
}

/* The string an entry's field points at, or NULL. */
static const char *field_string(int index, u32 field)
{
    u32 entry = items_entry(index);
    const u8 *p = entry != 0 ? script_memory(entry + field, 4) : NULL;

    return p != NULL && rd_u32(p) != 0 ? script_string(rd_u32(p)) : NULL;
}

const char *items_name(int index)
{
    const char *name = field_string(index, ITEM_NAME);

    return name != NULL ? name : "";
}

/* silver.exe 0x00506450 items_name_all, for one item. The original stops
 * when a token is not in the global text. */
const char *items_shown(int index)
{
    const char *token = field_string(index, ITEM_TOKEN);
    const char *name = field_string(index, ITEM_NAME);

    if (token != NULL) {
        const struct text_record *r = s_text_loaded ? text_token(&s_text, ITEM_TOKENS, token) : NULL;

        return r != NULL ? r->text : token;
    }
    return name != NULL ? name : ITEM_NO_NAME;
}

int items_check(void)
{
    int i, j;

    if (!items_load()) {
        printf("items: %s does not load\n", ITEMS_SCRIPT);
        return 1;
    }
    for (i = 0; i < items_count(); i++) {
        const u8 *e = script_memory(items_entry(i), ITEM_ENTRY);

        printf("%3d %-10s %-24s", i, items_name(i), items_shown(i));
        for (j = 0; j < ITEM_ENTRY; j += 4) {
            printf(" %08X", (unsigned)rd_u32(e + j));
        }
        printf("\n");
    }
    printf("%d items\n", items_count());
    pie_check();
    items_free();
    return 0;
}
