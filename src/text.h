/*
 * text.h - the game's text (.eng files): levels/global/global/GLOBAL.eng
 * for the menus and the interface, and one per scene
 * (levels/<area>/<scene>/<scene>.eng) for its dialogue.
 *
 * Each byte i of the file is XORed with (0x52 + 0x54 * i) & 0xFF. Once
 * decoded (silver.exe 0x0042C4D0 dialog_load, which the scene's start
 * runs on <scene>.ENG):
 *
 *    0  u32  the file's size
 *    4  u32  the number of conversations
 *    8  u32  the number of sequences
 *   12  u32  the number of texts
 *   16  u32  1: the scene loads the font SYSTFONT (8 of 933 files)
 *   20  12 bytes the original's pointers, meaningless on disk
 *   32  the conversations: each a 0x18 byte header, its name, a second
 *       name and the names of its sequences, NUL ended. In the header,
 *       +0 the number of sequences and +0x14 its flags (1: the
 *       conversation plays without stopping the game; 98 of 10098); the
 *       rest the original's, meaningless on disk.
 *   then the sequences: each a 0x14 byte header, +0 the number of
 *       items, then its name and the items, NUL ended. An item is a
 *       text's key, or a mark (dialog.h).
 *   then the texts, to the end: five NUL ended fields each, key,
 *       speaker, colour (RED, BLUE2, GREY, GREEN, PURPLE1, PURPLE2,
 *       BROWN, BLUE1), an animation (empty in all but a few) and the
 *       text. A form feed (0x0C) in the text starts a new page.
 *
 * Checked on every .eng of the CD release and of the Steam release, all
 * its languages: 933 files, 10098 conversations, 9544 sequences, 19818
 * texts, each file ending where its last text does (docs/formats.md);
 * every name a conversation gives is a sequence or IGNORE, and every
 * item a text or a mark, but one in the Steam release (make check counts
 * them).
 * The text is in the language of the files: the Steam release keeps
 * English in silver/ and the others in languages/.
 */

#ifndef SLV_TEXT_H
#define SLV_TEXT_H

#include "silver.h"

#define TEXT_GLOBAL "levels/global/global/GLOBAL.eng"

struct text_record {
    const char *key;
    const char *speaker;
    const char *colour;
    const char *anim;       /* the speaker's animation, or empty */
    const char *text;
};

struct text_conversation {
    const char *name;
    const char *second;     /* the second name the scripts give (an act: ACT_3, or NULL) */
    u32 flags;              /* TEXT_CONVERSATION_ */
    int count;
    const char **sequences; /* names */
};

#define TEXT_CONVERSATION_GOES_ON 0x1u  /* the game is not stopped */

struct text_sequence {
    const char *name;
    int count;
    const char **items;     /* text keys or marks */
};

struct text_file {
    int count;
    struct text_record *records;
    int conversation_count;
    struct text_conversation *conversations;
    int sequence_count;
    struct text_sequence *sequences;
    int systfont;           /* 1: the scene loads SYSTFONT */
    u8 *data;               /* the decoded file; owns the strings */
};

/* A sequence's mark (0x0055FA90 names, 0x0055FB0C numbers): BREAK1..20
 * are 1..20, INTERUPT and INTERUP2..9 21..29, TIMED 30; 0 when `name`
 * is none. */
int text_mark(const char *name);

/* Loads and decodes a .eng file. 0 when missing or not in the layout
 * above. */
int text_load(struct text_file *tf, const char *name);

void text_free(struct text_file *tf);

/* --text: prints a file's lines (key, speaker, text); 0 when it reads. */
int text_print(const char *name);

/* The record for `key` (exact case), or NULL. */
const struct text_record *text_find(const struct text_file *tf, const char *key);

/* A token of the global text: in `conversation`, the sequence `name`
 * (both without case), its first text's record; NULL when there is
 * none. The interface's words (conversation MENU) are tokens. */
const struct text_record *text_token(const struct text_file *tf, const char *conversation, const char *name);

/* The text for `key`, or `key` itself when the file has none, so a
 * missing text shows as its key rather than as nothing. */
const char *text_get(const struct text_file *tf, const char *key);

/* Loads every .eng in levels/ and prints the counts (`--texts`). 0 when
 * all load. */
int text_check_all(void);

#endif /* SLV_TEXT_H */
