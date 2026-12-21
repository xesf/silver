/*
 * text.c - the game's text (.eng files). The layout is in text.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "datafiles.h"
#include "text.h"
#include "textbox.h"
#include "util.h"

#define TEXT_HEADER_SIZE 0x20
#define TEXT_CONVERSATIONS 4
#define TEXT_SEQUENCES 8
#define TEXT_COUNT 12
#define TEXT_SYSTFONT 16
#define CONVERSATION_HEADER 0x18
#define CONVERSATION_COUNT 0x00
#define CONVERSATION_FLAGS 0x14
#define SEQUENCE_HEADER 0x14
#define SEQUENCE_COUNT 0x00
#define TEXT_KEY_START 0x52
#define TEXT_KEY_STEP 0x54

static void decode(u8 *p, size_t size)
{
    size_t i;

    for (i = 0; i < size; i++) {
        p[i] ^= (u8)(TEXT_KEY_START + TEXT_KEY_STEP * i);
    }
}

static const char *const MARKS[] = {
    "BREAK1", "BREAK2", "BREAK3", "BREAK4", "BREAK5", "BREAK6", "BREAK7", "BREAK8", "BREAK9",
    "BREAK10", "BREAK11", "BREAK12", "BREAK13", "BREAK14", "BREAK15", "BREAK16", "BREAK17",
    "BREAK18", "BREAK19", "BREAK20", "INTERUPT", "INTERUP2", "INTERUP3", "INTERUP4",
    "INTERUP5", "INTERUP6", "INTERUP7", "INTERUP8", "INTERUP9", "TIMED"
};
#define MARK_COUNT ((int)(sizeof(MARKS) / sizeof(MARKS[0])))
#define IGNORE_NAME "IGNORE"

int text_mark(const char *name)
{
    int i;

    for (i = 0; i < MARK_COUNT; i++) {
        if (strcasecmp(MARKS[i], name) == 0) {
            return i + 1;
        }
    }
    return 0;
}

/* The names that link to nothing: a conversation's sequence that is
 * not one (nor IGNORE), a sequence's item neither a text nor a mark. */
static int unlinked(const struct text_file *tf)
{
    int i, j, k, n = 0;

    for (i = 0; i < tf->conversation_count; i++) {
        const struct text_conversation *c = &tf->conversations[i];

        for (j = 0; j < c->count; j++) {
            int found = strcasecmp(c->sequences[j], IGNORE_NAME) == 0;

            for (k = 0; k < tf->sequence_count && !found; k++) {
                found = strcasecmp(tf->sequences[k].name, c->sequences[j]) == 0;
            }
            n += !found;
        }
    }
    for (i = 0; i < tf->sequence_count; i++) {
        const struct text_sequence *q = &tf->sequences[i];

        for (j = 0; j < q->count; j++) {
            int found = text_mark(q->items[j]) != 0;

            for (k = 0; k < tf->count && !found; k++) {
                found = strcasecmp(tf->records[k].key, q->items[j]) == 0;
            }
            n += !found;
        }
    }
    return n;
}

/* A reader over the decoded file: each call takes a header or a string
 * and fails at the end of the data. */
struct reader {
    const u8 *data;
    size_t size, at;
    int bad;
};

static const u8 *take(struct reader *r, size_t n)
{
    const u8 *p = r->data + r->at;

    if (r->bad || n > r->size - r->at) {
        r->bad = 1;
        return NULL;
    }
    r->at += n;
    return p;
}

static const char *take_string(struct reader *r)
{
    const u8 *p = r->data + r->at;
    const u8 *end = r->bad ? NULL : memchr(p, 0, r->size - r->at);

    if (end == NULL) {
        r->bad = 1;
        return "";
    }
    r->at += (size_t)(end - p) + 1;
    return (const char *)p;
}

/* `count` strings into a new array; a count larger than the bytes left
 * is damage. */
static const char **take_strings(struct reader *r, u32 count)
{
    const char **list;
    u32 i;

    if (count > r->size - r->at) {
        r->bad = 1;
        return NULL;
    }
    list = slv_alloc(((size_t)count + 1) * sizeof(*list));
    for (i = 0; i < count; i++) {
        list[i] = take_string(r);
    }
    return list;
}

/* silver.exe 0x0042C4D0 dialog_load (the reading; dialog.c links the
 * names) */
int text_load(struct text_file *tf, const char *name)
{
    struct reader r;
    size_t size;
    u32 conversations, sequences, count;
    const u8 *header;
    int i;

    memset(tf, 0, sizeof(*tf));
    tf->data = slv_load_file(name, &size);
    if (tf->data == NULL) {
        return 0;
    }
    decode(tf->data, size);
    if (size < TEXT_HEADER_SIZE || rd_u32(tf->data) != size) {
        goto bad;
    }
    conversations = rd_u32(tf->data + TEXT_CONVERSATIONS);
    sequences = rd_u32(tf->data + TEXT_SEQUENCES);
    count = rd_u32(tf->data + TEXT_COUNT);
    tf->systfont = rd_u32(tf->data + TEXT_SYSTFONT) != 0;
    if (conversations > size || sequences > size || count > size) {
        goto bad;
    }
    r.data = tf->data;
    r.size = size;
    r.at = TEXT_HEADER_SIZE;
    r.bad = 0;

    tf->conversations = slv_alloc((size_t)conversations * sizeof(*tf->conversations) + 1);
    tf->conversation_count = (int)conversations;
    for (i = 0; i < tf->conversation_count && !r.bad; i++) {
        struct text_conversation *c = &tf->conversations[i];

        header = take(&r, CONVERSATION_HEADER);
        if (header == NULL) {
            break;
        }
        c->count = (int)rd_u32(header + CONVERSATION_COUNT);
        c->flags = rd_u32(header + CONVERSATION_FLAGS);
        c->name = take_string(&r);
        c->second = take_string(&r);
        c->sequences = take_strings(&r, rd_u32(header + CONVERSATION_COUNT));
    }
    tf->sequences = slv_alloc((size_t)sequences * sizeof(*tf->sequences) + 1);
    tf->sequence_count = (int)sequences;
    for (i = 0; i < tf->sequence_count && !r.bad; i++) {
        struct text_sequence *q = &tf->sequences[i];

        header = take(&r, SEQUENCE_HEADER);
        if (header == NULL) {
            break;
        }
        q->count = (int)rd_u32(header + SEQUENCE_COUNT);
        q->name = take_string(&r);
        q->items = take_strings(&r, rd_u32(header + SEQUENCE_COUNT));
    }
    tf->records = slv_alloc((size_t)count * sizeof(*tf->records) + 1);
    tf->count = (int)count;
    for (i = 0; i < tf->count && !r.bad; i++) {
        struct text_record *t = &tf->records[i];

        t->key = take_string(&r);
        t->speaker = take_string(&r);
        t->colour = take_string(&r);
        t->anim = take_string(&r);
        t->text = take_string(&r);
        if (t->key[0] == '\0') {
            r.bad = 1;
        }
    }
    if (r.bad || r.at != size) {
        goto bad;
    }
    return 1;

bad:
    slv_log("%s: not a text file\n", name);
    text_free(tf);
    return 0;
}

void text_free(struct text_file *tf)
{
    int i;

    for (i = 0; tf->conversations != NULL && i < tf->conversation_count; i++) {
        free((void *)tf->conversations[i].sequences);
    }
    for (i = 0; tf->sequences != NULL && i < tf->sequence_count; i++) {
        free((void *)tf->sequences[i].items);
    }
    free(tf->conversations);
    free(tf->sequences);
    free(tf->records);
    free(tf->data);
    memset(tf, 0, sizeof(*tf));
}

const struct text_record *text_find(const struct text_file *tf, const char *key)
{
    int i;

    for (i = 0; i < tf->count; i++) {
        if (strcmp(tf->records[i].key, key) == 0) {
            return &tf->records[i];
        }
    }
    return NULL;
}

/* A sequence by its name, without case; the last of that name. */
static const struct text_sequence *text_sequence(const struct text_file *tf, const char *name)
{
    int i;

    for (i = tf->sequence_count - 1; i >= 0; i--) {
        if (strcasecmp(tf->sequences[i].name, name) == 0) {
            return &tf->sequences[i];
        }
    }
    return NULL;
}

/* silver.exe 0x00435BD0 text_token. The original compares upper-cased
 * names, and stops when the token is not found. */
const struct text_record *text_token(const struct text_file *tf, const char *conversation, const char *name)
{
    const struct text_conversation *c = NULL;
    int i;

    for (i = 0; i < tf->conversation_count && c == NULL; i++) {
        if (strcasecmp(tf->conversations[i].name, conversation) == 0) {
            c = &tf->conversations[i];
        }
    }
    for (i = 0; c != NULL && i < c->count; i++) {
        if (strcasecmp(c->sequences[i], name) == 0) {
            const struct text_sequence *seq = text_sequence(tf, c->sequences[i]);

            return seq != NULL && seq->count > 0 ? text_find(tf, seq->items[0]) : NULL;
        }
    }
    return NULL;
}

const char *text_get(const struct text_file *tf, const char *key)
{
    const struct text_record *r = text_find(tf, key);

    return r != NULL ? r->text : key;
}

int text_check_all(void)
{
    struct datafiles list;
    int i, k, bad = 0, texts = 0, conversations = 0, sequences = 0, loose = 0, total, over = 0, colours = 0;

    memset(&list, 0, sizeof(list));
    datafiles_find(&list, "levels", ".eng", 3);
    for (i = 0; i < list.count; i++) {
        struct text_file tf;

        if (text_load(&tf, list.name[i])) {
            texts += tf.count;
            conversations += tf.conversation_count;
            sequences += tf.sequence_count;
            loose += unlinked(&tf);
            for (k = 0; k < tf.count; k++) {
                over += textbox_overflows(tf.records[k].text);
                colours += !textbox_colour_known(tf.records[k].colour);
            }
            text_free(&tf);
        } else {
            printf("%s damaged\n", list.name[i]);
            bad++;
        }
    }
    printf("%d text files, %d conversations, %d sequences, %d texts, %d damaged, %d names linking"
           " to nothing\n", list.count, conversations, sequences, texts, bad, loose);
    printf("text box: %d pages go on to a second box, %d texts with a colour it has not\n", over, colours);
    total = list.count;
    datafiles_free(&list);
    return total > 0 && bad == 0 ? 0 : 1;
}

int text_print(const char *name)
{
    struct text_file tf;
    int i;

    if (!text_load(&tf, name)) {
        fprintf(stderr, "%s: cannot read\n", name);
        return 1;
    }
    for (i = 0; i < tf.count; i++) {
        printf("%-10s %-10s %s\n", tf.records[i].key, tf.records[i].speaker != NULL ? tf.records[i].speaker : "",
               tf.records[i].text != NULL ? tf.records[i].text : "");
    }
    text_free(&tf);
    return 0;
}
