/*
 * scriptview.c - a readable listing of a script (scriptview.h).
 *
 * Names: vN an engine variable, fN an engine function, oK.0xOFF:S a
 * field of engine object kind K, d[0xOFF] a data word (its offset in
 * the data), &d[0xOFF] its address, "text" when the address is a string.
 */

#include <stdio.h>
#include <string.h>

#include "script.h"
#include "scriptview.h"

static const struct script *s;
static int s_failed;

static s32 code(s32 at)
{
    s32 words = (s32)((s->data - s->code) / 4);

    if (at < 0 || at >= words) {
        s_failed = 1;
        return 0;
    }
    return (s32)rd_u32(s->bytes + s->code + 4 * (u32)at);
}

static void indent(int depth)
{
    printf("%*s", depth * 4, "");
}

/* A data address as d[...] or a string. */
static void print_address(u32 address, int deref)
{
    u32 offset = address - s->address;

    if (address < s->address || offset < s->data || offset >= s->data + s->data_size) {
        printf("%s0x%08X", deref ? "*" : "", (unsigned)address);
        return;
    }
    if (!deref) {
        const char *text = script_string(address);
        size_t n = text != NULL ? strlen(text) : 0, i;
        int printable = n > 1 && n < 80;   /* one byte is more often a table */

        for (i = 0; printable && i < n; i++) {
            printable = text[i] >= 32 && text[i] < 127;
        }
        if (printable) {
            printf("\"%s\"", text);
            return;
        }
        printf("&");
    }
    printf("d[0x%X]", (unsigned)(offset - s->data));
}

static s32 print_expression(s32 at);

static s32 print_args(s32 at, s32 n)
{
    s32 i;

    printf("(");
    for (i = 0; i < n; i++) {
        if (i > 0) {
            printf(", ");
        }
        at = print_expression(at);
    }
    printf(")");
    return at;
}

/* A label as an operand or a target; returns the word after it. */
static s32 print_label(s32 at)
{
    s32 kind = code(at + 1) & 0xFFFF;
    u32 modifier = (u32)code(at + 1) & 0xFFFF0000u;

    if (modifier == 0x80000000u) printf("-");
    if (modifier == 0x20000000u) printf("!");
    if (modifier == 0x40000000u) printf("~");
    switch (kind) {
    case SCRIPT_LABEL_VARIABLE:
        printf("v%d", (int)code(at + 3));
        if (code(at + 4) != 4) printf(":%d", (int)code(at + 4));
        return at + 5;
    case SCRIPT_LABEL_FIELD:
        printf("o%d.0x%X", (int)code(at + 2), (unsigned)code(at + 3));
        if (code(at + 4) != 4) printf(":%d", (int)code(at + 4));
        return at + 5;
    case SCRIPT_LABEL_ARRAY:
        print_address((u32)code(at + 2), 1);
        printf("[");
        at = print_expression(at + 3);
        printf("]");
        return at;
    case SCRIPT_LABEL_DATA:
        print_address((u32)code(at + 2), 1);
        return at + 3;
    case SCRIPT_LABEL_ADDRESS:
        print_address((u32)code(at + 2), 0);
        return at + 3;
    case SCRIPT_LABEL_NATIVE:
        printf("f%d", (int)code(at + 2));
        return print_args(at + 4, code(at + 3));
    case SCRIPT_LABEL_NATIVE_ADDRESS:
        printf("&f%d", (int)code(at + 2));
        return at + 4;
    default:
        printf("?label%d", (int)kind);
        s_failed = 1;
        return at + 2;
    }
}

static const char *operator_name(s32 type, s32 op)
{
    static const char *const arithmetic[] = { "?", "+", "-", "*", "/", "%", "|", "&", "^", "<<", ">>" };
    static const char *const compare[] = { "<=", ">=", "==", "!=", "<", ">" };
    static const char *const logic[] = { "&&", "||", "!" };

    if (type == SCRIPT_TOKEN_ARITHMETIC && op >= 1 && op <= 10) return arithmetic[op];
    if (type == SCRIPT_TOKEN_COMPARE && op >= 0 && op <= 5) return compare[op];
    if ((type == SCRIPT_TOKEN_LOGIC || type == SCRIPT_TOKEN_COMPARE) && op >= 0 && op <= 2) return logic[op];
    return "?op";
}

static s32 print_expression(s32 at)
{
    s32 n, i;

    if (code(at) != SCRIPT_TOKEN_EXPRESSION) {
        printf("?expr");
        s_failed = 1;
        return at + 1;
    }
    n = code(at + 1);
    at += 2;
    if (n > 1) printf("(");
    for (i = 0; i < n && !s_failed; i++) {
        s32 t = code(at);

        if (i > 0) printf(" ");
        switch (t) {
        case SCRIPT_TOKEN_LABEL: at = print_label(at); break;
        case SCRIPT_TOKEN_CONSTANT: printf("%d", (int)code(at + 1)); at += 2; break;
        case SCRIPT_TOKEN_ARITHMETIC:
        case SCRIPT_TOKEN_COMPARE:
            printf("%s", operator_name(t, code(at + 1)));
            at += 2;
            break;
        case SCRIPT_TOKEN_LOGIC:
            printf("%s ", operator_name(t, code(at + 1)));
            at = print_expression(at + 2);
            break;
        case SCRIPT_TOKEN_KEYWORD: printf("(float)"); at += 2; break;
        default: printf("?tok%d", (int)t); s_failed = 1; break;
        }
    }
    if (n > 1) printf(")");
    return at;
}

static s32 print_block(s32 at, int depth, s32 switch_at);

static s32 print_assignment(s32 at)
{
    static const char *const ops[] = { "++", "--", " = ", " += ", " -= ", " |= ", " &= " };
    s32 op = code(at + 1);

    if (op < 0 || op > 6) {
        s_failed = 1;
        return at + 2;
    }
    printf("%s", ops[op]);
    return op >= 2 ? print_expression(at + 2) : at + 2;
}

/* The case labels that land at `at` in the switch at `switch_at`. */
static void print_cases(s32 switch_at, s32 at, int depth)
{
    s32 n, i;

    if (switch_at < 0) {
        return;
    }
    n = code(switch_at + 2);
    for (i = 0; i < n && i < SCRIPT_SWITCH_CASES; i++) {
        if (switch_at + code(switch_at + 4 + SCRIPT_SWITCH_CASES + i) / 4 == at) {
            indent(depth - 1);
            printf("case %d:\n", (int)code(switch_at + 4 + i));
        }
    }
    if (code(switch_at + 3) != -1 && switch_at + code(switch_at + 3) / 4 == at) {
        indent(depth - 1);
        printf("default:\n");
    }
}

static s32 print_statement(s32 at, int depth, s32 *end)
{
    s32 t = code(at), k = code(at + 1);

    if (t == SCRIPT_TOKEN_BLOCK) {
        indent(depth);
        printf("/* the block goes on to word %d */\n", (int)(at + k));
        *end = at + k;
        return at + 2;
    }
    indent(depth);
    if (t == SCRIPT_TOKEN_LABEL) {
        switch (k) {
        case SCRIPT_LABEL_CALL:
            printf("entry_%d();\n", (int)code(at + 2));
            return at + 3;
        case SCRIPT_LABEL_NATIVE:
            at = print_label(at);
            printf(";\n");
            return at;
        case SCRIPT_LABEL_VARIABLE:
        case SCRIPT_LABEL_FIELD:
        case SCRIPT_LABEL_DATA:
        case SCRIPT_LABEL_ARRAY:
            at = print_label(at);
            at = print_assignment(at);
            printf(";\n");
            return at;
        default:
            break;
        }
    } else if (t == SCRIPT_TOKEN_KEYWORD) {
        switch (k) {
        case SCRIPT_KEYWORD_IF:
            printf("if ");
            at = print_expression(at + 2);
            printf(" {\n");
            at = print_block(at, depth + 1, -1);
            indent(depth);
            printf("}\n");
            return at;
        case SCRIPT_KEYWORD_ELSE:
            printf("else {\n");
            at = print_block(at + 2, depth + 1, -1);
            indent(depth);
            printf("}\n");
            return at;
        case SCRIPT_KEYWORD_WHILE:
            printf("while ");
            at = print_expression(at + 2);
            printf(" {\n");
            at = print_block(at, depth + 1, -1);
            indent(depth);
            printf("}\n");
            return at;
        case SCRIPT_KEYWORD_RETURN: printf("return;\n"); return at + 2;
        case SCRIPT_KEYWORD_BREAK: printf("break;\n"); return at + 2;
        case SCRIPT_KEYWORD_SWITCH: {
            s32 sw = at;

            printf("switch ");
            at = print_expression(at + SCRIPT_SWITCH_WORDS);
            printf(" {\n");
            at = print_block(at, depth + 1, sw);
            indent(depth);
            printf("}\n");
            return at;
        }
        default:
            break;
        }
    }
    printf("?statement %d %d\n", (int)t, (int)k);
    s_failed = 1;
    return at + 2;
}

static s32 print_block(s32 at, int depth, s32 switch_at)
{
    s32 end;

    if (code(at) != SCRIPT_TOKEN_BLOCK) {
        s_failed = 1;
        return at + 1;
    }
    end = at + code(at + 1);
    at += 2;
    while (at < end && !s_failed) {
        print_cases(switch_at, at, depth);
        at = print_statement(at, depth, &end);
    }
    return at;
}

int scriptview_list(const char *name)
{
    struct script script;
    int i;

    if (!script_load(&script, name)) {
        fprintf(stderr, "silver: cannot load the script %s\n", name);
        return 1;
    }
    s = &script;
    s_failed = 0;
    printf("/* %s: %d entries, %u code bytes, %u data bytes */\n", name, script.entry_count,
           (unsigned)(script.data - script.code), (unsigned)script.data_size);
    for (i = 0; i < script.entry_count && !s_failed; i++) {
        u32 address = rd_u32(script.bytes + script.entries + 4 * (u32)i);
        s32 at = (s32)((address - script.address - script.code) / 4);

        printf("\nentry_%d() /* word %d */\n{\n", i, (int)at);
        print_block(at, 1, -1);
        printf("}\n");
    }
    script_free(&script);
    if (s_failed) {
        fprintf(stderr, "silver: %s does not decode\n", name);
        return 1;
    }
    return 0;
}
