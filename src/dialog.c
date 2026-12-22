/*
 * dialog.c - the conversations of a scene and the cutscene commands of
 * the scripts (dialog.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clock.h"
#include "controltext.h"
#include "control.h"
#include "dialog.h"
#include "input.h"
#include "mixer.h"
#include "object.h"
#include "party.h"
#include "options.h"
#include "save.h"
#include "script.h"
#include "sfx.h"
#include "stream.h"
#include "text.h"
#include "textbox.h"
#include "util.h"

#define NATIVE_CONVERSATION_START 75    /* 0x0042DDE8 */
#define NATIVE_CONVERSATION_BREAK 109   /* 0x0042D4C4 */
#define NATIVE_CONVERSATION_STOP 210    /* 0x0042D36C */
#define NATIVE_CONVERSATION_RESUME 223  /* 0x0042D3AC */
#define NATIVE_TIMER_MARK 213           /* 0x00434C58 */
#define NATIVE_TIMER_PAST 297           /* 0x00434C88 */
#define NATIVE_TIMER_BETWEEN 298        /* 0x00434CCC */
#define NATIVE_TALKING_WITH 295         /* 0x00432B84 */
#define NATIVE_SET_VARIATION 269        /* 0x00436D44 */
#define NATIVE_VARIATION 110            /* 0x00436DDC */

/* 0x00592A84: 1 when the player started the conversation by talking to
 * a character (0x0042DAC4, which also keeps it at 0x00592A80), 0 when
 * a script did (engine function 75). Ours: the player cannot yet. */
static int s_by_player;
static u32 s_talked_by;                 /* 0x00592A80: the hero who talked */
#define SCRIPT_VAR_SHORT_NAMES 38       /* 0x005D3AE4: charstat.sct's pairs (short name, name), 0 ending */
#define SHORT_NAME_PAIR 8
#define TALK_NAME_SIZE 16               /* ours: two short names (0x0068D6F4) */
#define SCRIPT_VAR_TIME 54              /* 0x00691658 */
#define SCRIPT_VAR_TIME_2 91            /* the same address */
#define COUNTER_HZ 1193182.0            /* the performance counter on Windows 9x */
#define COUNTER_UNIT 100000.0           /* 0x0057547C */

/* The marks a sequence holds (text_mark). */
enum {
    MARK_BREAK_LAST = 20,
    MARK_INTERUPT_FIRST = 21,
    MARK_INTERUPT_LAST = 29,
    MARK_TIMED = 30
};
#define MARK_BREAK_FIRST 1

/* Engine function 109's answers (0x0042D4C4). */
#define BREAK_NONE 0            /* no conversation */
#define BREAK_NOT_YET (-1)      /* at a break, not waiting yet */
#define BREAK_NOT_A_BREAK 0x40  /* the item is not a break */

#define IGNORE_NAME "IGNORE"    /* 0x00579044 */
#define CHOICE_MARKS "$+?"      /* a key's first character: a choice */
#define QUESTION_MARK '?'       /* a yes/no question (0x0042BE18's 0x3F) */
#define HEROES_MARK '+'         /* the player chooses the heroes (0x004297D5) */
#define SOUND_REFUSED 0x66      /* 0x00429983: a choice the rules refuse */

/* The question box's answers (0x005929AC), engine function 74's. */
#define ANSWER_NONE (-1)        /* 0x00435D34, when a box opens */
#define ANSWER_NO 0             /* its first button (0x005929B0, bit 0x40 of 0x00592923) */
#define ANSWER_YES 1            /* its second (0x005929BC, bit 0x80) */
#define NATIVE_ANSWER 74        /* 0x00435CFC */
#define NATIVE_ANSWER_CLEAR 219 /* 0x00435D34 */
#define SOUND_FOCUS 0x62        /* 0x0053437C: the pointer goes to another button */
#define SOUND_ANSWER 0x61       /* 0x0042A136: a button is clicked */

/* How a line ends (0x0055FB94), and the game's option (0x00569DDC). */
enum { LINE_TEXT = 1, LINE_SPEECH = 2, LINE_BOTH = 3 };
SLV_STATIC_ASSERT(LINE_TEXT == OPTIONS_DIALOG_TEXT && LINE_SPEECH == OPTIONS_DIALOG_SPEECH, line_modes);

/* Ours: how long a page of text shows. */
#define PAGE_TICKS (2 * CLOCK_TICKS_PER_SECOND)
#define PAGE_CHARS_PER_SECOND 20
#define PAGE_BREAK '\f'

/* An item of a sequence, linked (0x0042E260). */
enum { ITEM_END, ITEM_MARK, ITEM_LINE };
struct item {
    int kind;
    int value;                  /* the mark, or the text's index */
};

/* A conversation's entry, linked (0x0042C4D0): a sequence, a place to
 * go back to (the original's numbers under 1000: an IGNORE's 0, or the
 * last entry made one), or the end (-1). */
enum { SLOT_SEQUENCE, SLOT_PLACE, SLOT_END };
struct slot {
    int kind;
    int value;
};

struct conversation {
    int position;               /* +0x04 */
    struct slot *slots;         /* +0x10, count + 1 */
};

struct sequence {
    int position;               /* +0x04 */
    struct item *items;         /* +0x0C, count + 1: the last ITEM_END */
};

static struct {
    struct text_file text;
    int loaded;
    char level[64], scene[64];
    struct conversation *conversations;
    struct sequence *sequences;
    int playing;                /* the sequence playing (0x00592A78), or -1 */
    int goes_on;                /* its conversation's flag 1 (0x00592A9C) */
    int line;                   /* a line plays (the sequence's +0x10) */
    int line_mode;              /* 0x0055FB94 */
    int paused;                 /* 0x00592A5C */
    int control;                /* the control mode found at the start (0x00592A90) */
    int interrupt;              /* 0x00592A54 */
    const char *page;           /* the text box (0x0055FB98): the page shown, or NULL */
    int record;                 /* ours: its line's text, */
    enum input_device told;     /* and the device its controls are told for */
    const char *speaker;
    const char *colour;         /* its colour name (text_record) */
    int page_ticks;
    u32 line_tick;              /* when the line started */
    u32 speech_ticks;           /* ours: its speech's length, without sound output */
    int asking;                 /* a question's box waits for its answer */
    int choosing;               /* a '+' line's box waits for the heroes chosen */
    struct party_choice choice;
    int choice_focus;           /* ours: the portrait the action takes or drops; choice.count is OK */
    int focus;                  /* the answer the action gives: ANSWER_NO or ANSWER_YES */
} d = { .playing = -1 };

static int s_answer = ANSWER_NONE;          /* 0x005929AC */

static s32 s_mark;                          /* 0x00592A8C */

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int same(const char *a, const char *b)
{
    while (*a != 0 && upper((u8)*a) == upper((u8)*b)) {
        a++;
        b++;
    }
    return upper((u8)*a) == upper((u8)*b);
}

/* ---- the timer ------------------------------------------------------- */

s32 dialog_time(void)
{
    return (s32)((double)g_tick_count * COUNTER_HZ / (COUNTER_UNIT * CLOCK_TICKS_PER_SECOND));
}

void dialog_tick(void)
{
    s32 t = dialog_time();

    script_set_variable(SCRIPT_VAR_TIME, t);
    script_set_variable(SCRIPT_VAR_TIME_2, t);
}

/* silver.exe 0x00434C58 */
static s32 native_timer_mark(s32 a, s32 b, s32 c, s32 e)
{
    (void)a;
    (void)b;
    (void)c;
    (void)e;
    s_mark = dialog_time();
    return s_mark;
}

/* silver.exe 0x00434C88 */
static s32 native_timer_past(s32 n, s32 b, s32 c, s32 e)
{
    (void)b;
    (void)c;
    (void)e;
    return dialog_time() - s_mark >= n;
}

/* silver.exe 0x00434CCC */
static s32 native_timer_between(s32 lo, s32 hi, s32 c, s32 e)
{
    s32 t = dialog_time() - s_mark;

    (void)c;
    (void)e;
    return t >= lo && t <= hi;
}

/* ---- linking --------------------------------------------------------- */

/* silver.exe 0x0042E260: a text by its key, or a mark. */
static struct item find_item(const char *name)
{
    struct item it = { ITEM_END, 0 };
    int i;

    for (i = 0; i < d.text.count; i++) {
        if (same(d.text.records[i].key, name)) {
            it.kind = ITEM_LINE;
            it.value = i;
            return it;
        }
    }
    it.value = text_mark(name);
    if (it.value != 0) {
        it.kind = ITEM_MARK;
    } else {
        slv_log("'%s' Is An Unknown Keyword Or Phrase.\n", name);
    }
    return it;
}

/* silver.exe 0x0042B3AC: a sequence by its name, IGNORE never; -1. */
static int find_sequence(const char *name)
{
    int i;

    for (i = d.text.sequence_count - 1; i >= 0; i--) {
        const char *n = d.text.sequences[i].name;

        if (!same(n, IGNORE_NAME) && same(n, name)) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x0042C4D0 dialog_load, the linking: the sequences' items,
 * then the conversations' sequences. `last` is the original's last
 * sequence seen, which a conversation's IGNORE leaves as it was. */
static void link_all(void)
{
    int i, j, last = d.text.sequence_count - 1;

    d.sequences = slv_alloc((size_t)d.text.sequence_count * sizeof(*d.sequences) + 1);
    for (i = 0; i < d.text.sequence_count; i++) {
        const struct text_sequence *q = &d.text.sequences[i];

        d.sequences[i].items = slv_alloc(((size_t)q->count + 1) * sizeof(struct item));
        if (same(q->name, IGNORE_NAME)) {
            continue;
        }
        for (j = 0; j < q->count; j++) {
            d.sequences[i].items[j] = find_item(q->items[j]);
        }
    }
    d.conversations = slv_alloc((size_t)d.text.conversation_count * sizeof(*d.conversations) + 1);
    for (i = 0; i < d.text.conversation_count; i++) {
        const struct text_conversation *c = &d.text.conversations[i];
        struct slot *slots = slv_alloc(((size_t)c->count + 1) * sizeof(*slots));
        int back = -1;

        d.conversations[i].slots = slots;
        for (j = 0; j < c->count; j++) {
            slots[j].kind = SLOT_PLACE;     /* the original's 0 */
            if (same(c->sequences[j], IGNORE_NAME)) {
                continue;
            }
            last = find_sequence(c->sequences[j]);
            if (last < 0) {
                slv_log("Conversation '%s' In Event '%s' Does Not Exist.\n", c->sequences[j], c->name);
                continue;
            }
            slots[j].kind = SLOT_SEQUENCE;
            slots[j].value = last;
        }
        /* The last entry, when an earlier one is the same, goes back. */
        for (j = 0; j < c->count - 1 && last >= 0; j++) {
            if (slots[j].kind == SLOT_SEQUENCE && slots[j].value == last) {
                back = j;
                break;
            }
        }
        if (back < 0) {
            slots[c->count].kind = SLOT_END;
        } else {
            slots[c->count - 1].kind = SLOT_PLACE;
            slots[c->count - 1].value = back;
        }
    }
}

static void unlink_all(void)
{
    int i;

    for (i = 0; d.sequences != NULL && i < d.text.sequence_count; i++) {
        free(d.sequences[i].items);
    }
    for (i = 0; d.conversations != NULL && i < d.text.conversation_count; i++) {
        free(d.conversations[i].slots);
    }
    free(d.sequences);
    free(d.conversations);
    d.sequences = NULL;
    d.conversations = NULL;
}

int dialog_enter_scene(const char *level, const char *scene)
{
    char name[256];

    dialog_leave_scene();
    snprintf(d.level, sizeof(d.level), "%s", level);
    snprintf(d.scene, sizeof(d.scene), "%s", scene);
    snprintf(name, sizeof(name), "levels/%s/%s/%s.ENG", level, scene, scene);
    d.loaded = text_load(&d.text, name);
    if (d.loaded) {
        link_all();
    }
    return d.loaded;
}

static void close_box(void)
{
    d.asking = 0;
    d.choosing = 0;
    d.page = NULL;
    d.speaker = NULL;
    d.colour = NULL;
}

void dialog_leave_scene(void)
{
    d.playing = -1;
    d.line = 0;
    close_box();
    unlink_all();
    if (d.loaded) {
        text_free(&d.text);
    }
    d.loaded = 0;
}

/* ---- playing --------------------------------------------------------- */

static int page_length(const char *page)
{
    return (int)(textbox_page_end(page) - page);
}

static void show_page(const char *page)
{
    d.page = page;
    d.page_ticks = PAGE_TICKS + page_length(page) * CLOCK_TICKS_PER_SECOND / PAGE_CHARS_PER_SECOND;
}

/* Ours: the action, or a click or tap, skips. A press is seen by every
 * tick of its frame, so it skips once: it has to be gone before another
 * does, and the press that began a talk skips none of it. */
static int s_skip_used;

static int skip_pressed(void)
{
    /* A click does not skip while it walks the hero, nor the action what
     * is only heard then. */
    int walks = control_mode() == CONTROL_USER;
    int pressed = (input_pressed(INPUT_CONFIRM) && (d.page != NULL || !walks)) || (g_input.tapped && !walks);

    if (!input_pressed(INPUT_CONFIRM) && !g_input.tapped) {
        s_skip_used = 0;
    }
    if (!pressed || s_skip_used) {
        return 0;
    }
    s_skip_used = 1;
    return 1;
}

/* Ours: the line's voice ends with its text, so that the talk goes on. */
static void skip_voice(void)
{
    if (d.line && (d.line_mode & LINE_SPEECH)) {
        slv_log("line skipped at tick %u\n", (unsigned)g_tick_count);
        stream_stop_speech();
        d.speech_ticks = 0;
    }
}

/* Ours: the next page when its time is up or the action skips it; the
 * last one, or a voice alone, skipped ends the line. */
static void box_tick(void)
{
    const char *next;
    int at, skip = skip_pressed();

    if (d.page == NULL) {
        if (skip) {
            skip_voice();
        }
        return;
    }
    if (d.line && d.told != g_input.last_device) {
        const struct text_record *t = &d.text.records[d.record];
        const char *before = controltext(t->key, t->text, d.told), *told;
        int lesson = before != t->text;

        d.told = g_input.last_device;
        told = controltext(t->key, t->text, d.told);
        if (lesson || told != t->text) {
            show_page(told);            /* a lesson, told for the other device */
        }
    }
    if (d.goes_on && d.line && d.playing >= 0 && textbox_page_end(d.page)[0] == 0) {
        /* Its last page stays (0x0042D0D6). Ours: one of several goes
         * back to the first, where a lesson says what to press. */
        const struct text_record *t = &d.text.records[d.record];
        const char *first = controltext(t->key, t->text, d.told);

        if (d.page != first && --d.page_ticks <= 0) {
            show_page(first);
        }
        return;
    }
    if (d.choosing && textbox_page_end(d.page)[0] == 0) {
        /* 0x00429907: a click on a portrait takes or drops it, on OK
         * ends the choice. Ours: left and right move between them. */
        if (input_pressed(INPUT_LEFT) || input_pressed(INPUT_RIGHT)) {
            int n = d.choice.count + 1;

            d.choice_focus = (d.choice_focus + (input_pressed(INPUT_LEFT) ? n - 1 : 1)) % n;
            sfx_play(SOUND_FOCUS);
        }
        if (input_pointing() && (at = textbox_choice_at(g_input.pointer_x, g_input.pointer_y)) >= 0) {
            d.choice_focus = at;
            if (g_input.tapped) {
                dialog_pick(at < d.choice.count ? at : -1);
                return;
            }
        }
        if (input_pressed(INPUT_CONFIRM)) {
            dialog_pick(d.choice_focus < d.choice.count ? d.choice_focus : -1);
        }
        return;
    }
    if (d.asking && textbox_page_end(d.page)[0] == 0) {
        /* 0x0042A063: the last page stays until a button answers. Ours:
         * left and right take the other button, the action answers. */
        if (input_pressed(INPUT_LEFT) || input_pressed(INPUT_RIGHT)) {
            d.focus = d.focus == ANSWER_YES ? ANSWER_NO : ANSWER_YES;
            sfx_play(SOUND_FOCUS);
        }
        if (input_pointing() && (at = textbox_answer_at(g_input.pointer_x, g_input.pointer_y)) >= 0) {
            d.focus = at;               /* 0x0042A063: the buttons */
            if (g_input.tapped) {
                dialog_answer(d.focus);
                return;
            }
        }
        if (input_pressed(INPUT_CONFIRM)) {
            dialog_answer(d.focus);
        }
        return;
    }
    if (--d.page_ticks > 0 && !skip) {
        return;
    }
    next = textbox_page_end(d.page);
    if (*next == PAGE_BREAK) {
        show_page(next + 1);
    } else if (*next != 0) {
        show_page(next);
    } else {
        close_box();
        if (skip) {
            skip_voice();
        }
    }
}

static unsigned s_line_serial;          /* ours: counts the lines started */

/* silver.exe 0x0042B9F8 dialog_start_line, the parts done. */
static void start_line(int index)
{
    const struct text_record *t = &d.text.records[index];
    const char *key = t->key;
    char path[256];

    d.line = 1;
    d.line_mode = 0;
    s_skip_used = 1;
    s_line_serial++;
    slv_log("line %s, %s, at tick %u: %s\n", t->key, t->speaker, (unsigned)g_tick_count, t->text != NULL ? t->text : "");
    if (object_find_speaker(t->speaker) == 0) {
        /* The original does not start it; the line ends next tick. */
        slv_log("Character '%s' Not Found In Hero/NPC Lists\n", t->speaker);
        return;
    }
    d.line_mode = g_options.dialog | (g_options.subtitles ? LINE_TEXT : 0);  /* COM_DIA, 0x00569DDC */
    if (d.goes_on) {
        d.line_mode = LINE_TEXT;
    } else if (key[0] != 0 && strchr(CHOICE_MARKS, key[0]) != NULL) {
        if (key[0] == HEROES_MARK) {
            d.choosing = 1;
            party_choice_start(&d.choice);
            d.choice_focus = d.choice.count;    /* ours: OK first */
        }
        if (key[0] == QUESTION_MARK) {
            d.asking = 1;
            d.focus = ANSWER_YES;       /* ours */
            s_answer = ANSWER_NONE;
        }
        key++;
        d.line_mode = LINE_BOTH;
    }
    if (d.line_mode & LINE_SPEECH) {
        /* 0x0046A588: "%s%s.WAV", the scene's folder and the key. */
        snprintf(path, sizeof(path), "levels/%s/%s/%s.WAV", d.level, d.scene, key);
        if (!stream_play_speech(path)) {
            d.line_mode = LINE_TEXT;
        }
        d.line_tick = g_tick_count;
        d.speech_ticks = (u32)stream_speech_ms() * CLOCK_TICKS_PER_SECOND / 1000u;
    }
    if (d.line_mode & LINE_TEXT) {
        d.speaker = t->speaker;
        d.colour = t->colour;
        d.record = index;
        d.told = g_input.last_device;
        show_page(controltext(t->key, t->text, d.told));
    }
}

/* silver.exe 0x0042CD90 the end: 0x0042CEE4. */
static void finish(void)
{
    control_set(d.control);
    d.sequences[d.playing].position = -1;
    d.playing = -1;
    d.line = 0;
    close_box();
}

/* Ours: without sound output, a voice ends as it starts; the speech
 * then lasts its length in logic ticks. */
static int speech_done(void)
{
    if (!mixer_is_open()) {
        return g_tick_count - d.line_tick >= d.speech_ticks;
    }
    return stream_speech_done();
}

static int line_done(void)
{
    switch (d.line_mode) {
    case LINE_TEXT:
        return d.page == NULL;
    case LINE_SPEECH:
        return speech_done();
    case LINE_BOTH:
        return speech_done() && d.page == NULL;
    default:
        return 1;
    }
}

/* silver.exe 0x0042CD90 dialog_update */
void dialog_update(void)
{
    struct sequence *q;
    struct item it;

    box_tick();
    if (d.playing < 0) {
        return;
    }
    q = &d.sequences[d.playing];
    if (d.line && d.goes_on) {
        /* 0x0042D0D6: a line of a conversation that goes on (a hint)
         * holds until engine function 210 stops it, which gives no
         * control back: the script set its own. */
        return;
    }
    if (d.line) {
        if (line_done()) {
            d.line = 0;
            d.line_mode = 0;
            q->position++;
        }
        return;
    }
    it = q->items[q->position];
    switch (it.kind) {
    case ITEM_END:
        finish();
        break;
    case ITEM_MARK:
        if (it.value <= MARK_BREAK_LAST) {
            if (!d.paused) {
                control_set(d.control);     /* 0x0042CF1F */
                d.paused = 1;
            }
        } else if (it.value <= MARK_INTERUPT_LAST) {
            q->position++;
        } else {
            /* TIMED: the next line. */
            q->position++;
            if (q->items[q->position].kind == ITEM_LINE) {
                start_line(q->items[q->position].value);
            }
        }
        break;
    case ITEM_LINE:
        start_line(it.value);
        it = q->items[q->position + 1];
        if (it.kind == ITEM_MARK && it.value >= MARK_INTERUPT_FIRST && it.value <= MARK_INTERUPT_LAST) {
            d.interrupt = 1;
        }
        break;
    }
}

unsigned dialog_line_serial(void)
{
    return s_line_serial;
}

const char *dialog_subtitle(const char **speaker, const char **colour)
{
    if (speaker != NULL) {
        *speaker = d.speaker;
    }
    if (colour != NULL) {
        *colour = d.colour;
    }
    return d.page;
}

/* silver.exe 0x0042E120: the entry a conversation plays now. */
static int pick(const struct conversation *c)
{
    int i = c->position;

    if (c->slots[i].kind == SLOT_PLACE) {
        i = c->slots[i].value;
    }
    return i;
}

/* silver.exe 0x0042E188: a conversation by its two names; -1. */
static int find_conversation(const char *name, const char *second)
{
    int i;

    for (i = 0; i < d.text.conversation_count; i++) {
        const struct text_conversation *c = &d.text.conversations[i];

        if (same(c->name, name) && same(c->second, second)) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x00432B84: f295(object), whether the player is in a
 * conversation they started with that character (variable 32). */
static s32 native_talking_with(s32 object, s32 b, s32 c, s32 e)
{
    (void)b;
    (void)c;
    (void)e;
    if (object == 0) {
        slv_log("Accessing NULL Object (f295)\n");
        return 0;
    }
    return object == script_variable(SCRIPT_VAR_TALKED_TO) && control_mode() == CONTROL_DIALOG && s_by_player;
}

/* silver.exe 0x0042DFA8 dialog_start_conversation. 0 when it cannot
 * start (0x0042D98C). */
static int start_conversation(const char *name, const char *second, int by_player)
{
    struct conversation *conv;
    int index, at;

    if (!d.loaded) {
        slv_log("**** No Dialog File Loaded For This Scene ****\n");
        return 0;
    }
    if (d.playing >= 0) {
        slv_log("**** Conversation Already In Progress ****\n");
        return 0;
    }
    index = find_conversation(name, second);
    if (index < 0) {
        slv_log("**** Dialog Event '%s' '%s' Does Not Exist ****\n", name, second);
        return 0;
    }
    conv = &d.conversations[index];
    s_by_player = by_player;
    if (conv->slots[conv->position].kind == SLOT_END) {
        slv_log("**** All Dialog Event Variations Played ****\n");
        return 0;
    }
    at = pick(conv);
    if (conv->slots[at].kind != SLOT_SEQUENCE) {
        /* The original would take the number for a sequence. */
        slv_log("conversation %s %s: no sequence at %d\n", name, second, at);
        return 0;
    }
    conv->position = at;
    d.goes_on = (d.text.conversations[index].flags & TEXT_CONVERSATION_GOES_ON) != 0;
    d.playing = conv->slots[at].value;
    d.sequences[d.playing].position = 0;
    d.line = 0;
    d.paused = 0;
    d.interrupt = 0;
    if (!d.goes_on) {
        conv->position++;
    }
    d.control = control_mode();     /* 0x0042E0DD */
    if (d.control == CONTROL_PIE_MENU) {
        d.control = CONTROL_USER;
    }
    control_set(CONTROL_DIALOG);
    slv_log("conversation %s %s: %s\n", name, second, d.text.sequences[d.playing].name);
    return 1;
}

/* Engine function 75 (silver.exe 0x0042DDE8): f75(name, second name). */
static s32 native_conversation_start(s32 name_at, s32 second_at, s32 c, s32 e)
{
    const char *name = script_string((u32)name_at);
    const char *second = script_string((u32)second_at);

    (void)c;
    (void)e;
    if (name == NULL || second == NULL) {
        slv_log("f75: no names at 0x%x 0x%x\n", (unsigned)name_at, (unsigned)second_at);
        return 0;
    }
    return start_conversation(name, second, 0);
}

static u32 word(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

/* silver.exe 0x00446E94: a character's short name (DVD for HDAVID):
 * its name less the kind letter, in charstat.sct's pairs; NULL. */
static const char *short_name(u32 object)
{
    const char *name = script_string(object + OBJECT_NAME);
    u32 at = (u32)script_variable(SCRIPT_VAR_SHORT_NAMES);

    if (name == NULL || name[0] == 0 || at == 0) {
        return NULL;
    }
    for (;; at += SHORT_NAME_PAIR) {
        u32 code = word(at);
        const char *n;

        if (code == 0) {
            return NULL;
        }
        n = script_string(word(at + 4));
        if (n != NULL && same(n, name + 1)) {
            return script_string(code);
        }
    }
}

/* The conversation a hero's talk with an NPC plays: the hero's short
 * name and the NPC's, and the NPC's act (part +0x80's PART_80_TAG). */
static int talk_names(u32 npc, u32 hero, char name[TALK_NAME_SIZE], const char **act)
{
    const char *h = short_name(hero), *n = short_name(npc);
    u32 part = word(npc + OBJECT_PART_80);

    *act = part != 0 ? script_string(part + PART_80_TAG) : NULL;
    if (h == NULL || n == NULL || *act == NULL) {
        return 0;
    }
    snprintf(name, TALK_NAME_SIZE, "%s%s", h, n);
    return 1;
}

/* silver.exe 0x0042D620: no conversation plays, no enemy is about, and
 * the talk's conversation has an entry left. */
int dialog_can_talk(u32 npc, u32 hero)
{
    char name[TALK_NAME_SIZE];
    const char *act;
    int index;

    if (!d.loaded || d.playing >= 0 || object_enemy_count() != 0 || !talk_names(npc, hero, name, &act)) {
        return 0;
    }
    index = find_conversation(name, act);
    return index >= 0 && d.conversations[index].slots[d.conversations[index].position].kind != SLOT_END;
}

/* silver.exe 0x0042DB24 dialog_control_event, 0x0042DAC4: the talk's
 * conversation, as the player's. */
int dialog_talk(u32 npc, u32 hero)
{
    char name[TALK_NAME_SIZE];
    const char *act;

    if (!talk_names(npc, hero, name, &act) || !start_conversation(name, act, 1)) {
        return 0;
    }
    s_talked_by = hero;
    return 1;
}

/* A conversation by the names at two script addresses, with the
 * original's message when there is none; -1. */
static int conversation_at(s32 name_at, s32 second_at)
{
    const char *name = script_string((u32)name_at);
    const char *second = script_string((u32)second_at);
    int index = name != NULL && second != NULL && d.loaded ? find_conversation(name, second) : -1;

    if (index < 0) {
        slv_log("**** Dialog Event '%s' '%s' Does Not Exist ****\n", name != NULL ? name : "?",
                second != NULL ? second : "?");
    }
    return index;
}

/* silver.exe 0x00436D44: f269(name, second name, entry), the entry the
 * conversation plays next; one out of its range is an error the
 * original reports and still sets. */
static s32 native_set_variation(s32 name_at, s32 second_at, s32 entry, s32 e)
{
    int index = conversation_at(name_at, second_at);

    (void)e;
    if (index < 0) {
        return 0;
    }
    if (entry < 0 || entry >= d.text.conversations[index].count) {
        slv_log("f269: entry %d out of 0..%d\n", (int)entry, d.text.conversations[index].count - 1);
        if (entry < 0 || entry > d.text.conversations[index].count) {
            return 0;               /* ours: kept inside the slots */
        }
    }
    d.conversations[index].position = entry;
    return 0;
}

/* silver.exe 0x00436DDC: f110(name, second name), the entry the
 * conversation plays next. */
static s32 native_variation(s32 name_at, s32 second_at, s32 c, s32 e)
{
    int index = conversation_at(name_at, second_at);

    (void)c;
    (void)e;
    return index < 0 ? 0 : d.conversations[index].position;
}

/* The mark the sequence is at, or 0. */
static int current_mark(void)
{
    const struct item *it;

    if (d.playing < 0) {
        return 0;
    }
    it = &d.sequences[d.playing].items[d.sequences[d.playing].position];
    return it->kind == ITEM_MARK ? it->value : 0;
}

/* Engine function 109 (silver.exe 0x0042D4C4): the break the
 * conversation waits at. */
static s32 native_conversation_break(s32 a, s32 b, s32 c, s32 e)
{
    int mark = current_mark();

    (void)a;
    (void)b;
    (void)c;
    (void)e;
    if (d.playing < 0) {
        return BREAK_NONE;
    }
    if (mark < MARK_BREAK_FIRST || mark > MARK_BREAK_LAST || d.line) {
        return BREAK_NOT_A_BREAK;
    }
    return d.paused ? mark : BREAK_NOT_YET;
}

/* Engine function 223 (silver.exe 0x0042D3AC): goes on from a break. */
static s32 native_conversation_resume(s32 a, s32 b, s32 c, s32 e)
{
    int mark = current_mark();

    (void)a;
    (void)b;
    (void)c;
    (void)e;
    if (d.playing < 0) {
        slv_log("**** No Conversation To Resume. ****\n");
        return 0;
    }
    if (d.line || mark == 0 || (mark >= MARK_INTERUPT_FIRST && mark <= MARK_INTERUPT_LAST)) {
        slv_log("Trying To Resume Conversation When Not Paused.\n");
        return 0;
    }
    d.paused = 0;
    d.sequences[d.playing].position++;
    control_set(CONTROL_DIALOG);
    return 0;
}

/* Engine function 210 (silver.exe 0x0042D36C): ends the conversation. */
static s32 native_conversation_stop(s32 a, s32 b, s32 c, s32 e)
{
    (void)a;
    (void)b;
    (void)c;
    (void)e;
    d.playing = -1;
    d.line = 0;
    close_box();
    return 0;
}

int dialog_question(int *yes)
{
    if (!d.asking || d.page == NULL || textbox_page_end(d.page)[0] != 0) {
        return 0;
    }
    if (yes != NULL) {
        *yes = d.focus == ANSWER_YES;
    }
    return 1;
}

const struct party_choice *dialog_heroes(int *focus)
{
    if (!d.choosing || d.page == NULL || textbox_page_end(d.page)[0] != 0) {
        return NULL;
    }
    if (focus != NULL) {
        *focus = d.choice_focus;
    }
    return &d.choice;
}

/* silver.exe 0x00429947 .. 0x00429B07: a portrait taken or dropped, or
 * OK: the choice made, the answer 1 (0x004299F8) and the box closed
 * (0x0042C3F0). */
int dialog_pick(int i)
{
    if (dialog_heroes(NULL) == NULL) {
        return 0;
    }
    if (i >= 0) {
        int done = party_choice_toggle(&d.choice, i);

        sfx_play(done ? SOUND_ANSWER : SOUND_REFUSED);
        return done;
    }
    sfx_play(SOUND_ANSWER);
    party_choice_apply(&d.choice);
    s_answer = ANSWER_YES;
    close_box();
    skip_voice();
    return 1;
}

/* silver.exe 0x0042A118: a button answers and the box closes
 * (0x0042C3F0), with its sound. */
int dialog_answer(int yes)
{
    if (!d.asking) {
        return 0;
    }
    s_answer = yes ? ANSWER_YES : ANSWER_NO;
    sfx_play(SOUND_ANSWER);
    slv_log("question answered %s\n", yes ? "yes" : "no");
    close_box();
    skip_voice();
    return 1;
}

/* silver.exe 0x00435CFC: f74(), the last question's answer; -1 while a
 * conversation plays (0x00592A78). */
static s32 native_answer(s32 a, s32 b, s32 c, s32 e)
{
    (void)a;
    (void)b;
    (void)c;
    (void)e;
    return d.playing >= 0 ? ANSWER_NONE : s_answer;
}

/* silver.exe 0x00435D34 dialog_answer_clear: f219(), the question box's answer forgotten,
 * once a script has acted on it. */
static s32 native_answer_clear(s32 a, s32 b, s32 c, s32 e)
{
    (void)a;
    (void)b;
    (void)c;
    (void)e;
    s_answer = ANSWER_NONE;
    return 0;
}

void dialog_init_natives(void)
{
    script_set_native(NATIVE_ANSWER, native_answer);
    script_set_native(NATIVE_ANSWER_CLEAR, native_answer_clear);
    script_set_native(NATIVE_CONVERSATION_START, native_conversation_start);
    script_set_native(NATIVE_TALKING_WITH, native_talking_with);
    script_set_native(NATIVE_SET_VARIATION, native_set_variation);
    script_set_native(NATIVE_VARIATION, native_variation);
    script_set_native(NATIVE_CONVERSATION_BREAK, native_conversation_break);
    script_set_native(NATIVE_CONVERSATION_STOP, native_conversation_stop);
    script_set_native(NATIVE_CONVERSATION_RESUME, native_conversation_resume);
    script_set_native(NATIVE_TIMER_MARK, native_timer_mark);
    script_set_native(NATIVE_TIMER_PAST, native_timer_past);
    script_set_native(NATIVE_TIMER_BETWEEN, native_timer_between);
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_DIALOG "DIAL"

void dialog_save(struct save_out *out)
{
    save_chunk_begin(out, SAVE_DIALOG);
    save_u32(out, s_talked_by);
    save_s32(out, s_mark);
    save_chunk_end(out);
}

int dialog_load_saved(struct save_in *in)
{
    if (!save_chunk(in, SAVE_DIALOG)) {
        return 0;
    }
    s_talked_by = load_u32(in);
    s_mark = load_s32(in);
    return !in->failed;
}
