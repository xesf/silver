/*
 * script.c - the scripts' loader and interpreter (script.h).
 *
 * The interpreter follows silver.exe's interp.c: a statement loop
 * (0x004F7800) that calls itself for each block, an expression evaluator
 * (0x004F82E8), the operators (0x004F87E8), the assignments (0x004F8010)
 * and the unary modifiers (0x004F902C). Where the original stops the
 * program with a message, this logs it and stops the script.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "datafiles.h"
#include "save.h"
#include "script.h"
#include "util.h"

#define RELOC_IN_DATA 0x80000000u
#define RELOC_TO_DATA 0x40000000u
#define RELOC_INDEX 0x3FFFFFFFu
#define WHILE_LIMIT 10000           /* "Timed Out In Script While Loop" */
#define SWITCH_STACK 128            /* "Switch Stack Overflow" at 0x80 */
#define WINDOW_MASK ((1u << SCRIPT_ADDR_WINDOW_BITS) - 1)

/* Unary modifiers, the high bits of a label's kind in an expression. */
#define MODIFIER_MASK 0xFFFF0000u
#define MODIFIER_NOT 0x20000000u        /* !x */
#define MODIFIER_COMPLEMENT 0x40000000u /* ~x */
#define MODIFIER_NEGATE 0x80000000u     /* -x */

/* Assignment operators. */
enum { ASSIGN_INCREMENT, ASSIGN_DECREMENT, ASSIGN_SET, ASSIGN_ADD, ASSIGN_SUBTRACT, ASSIGN_OR, ASSIGN_AND };

/* Arithmetic, comparison and logic operators. */
enum { OP_ADD = 1, OP_SUBTRACT, OP_MULTIPLY, OP_DIVIDE, OP_MODULO, OP_OR, OP_AND, OP_XOR, OP_SHIFT_LEFT, OP_SHIFT_RIGHT };
enum { CMP_LESS_EQUAL, CMP_GREATER_EQUAL, CMP_EQUAL, CMP_NOT_EQUAL, CMP_LESS, CMP_GREATER };
enum { LOGIC_AND, LOGIC_OR, LOGIC_NOT };

static struct script *s_loaded[SCRIPT_MAX_LOADED];
static u8 s_variables[SCRIPT_VARIABLE_COUNT][4];   /* little endian, as in memory */
/* silver.exe 0x00430DF0 debug_print: writes the text to the debug log
 * (0x0043CC58, on log 0x005D3A0C, channel 0x80, when the mask
 * 0x005600D4 lets it). The music code sends its troubles there too. */
static s32 native_debug_print(s32 text, s32 b, s32 c, s32 d)
{
    static s32 s_last;                  /* ours: a line said again at once is logged once */
    const char *t = script_string((u32)text);

    (void)b, (void)c, (void)d;
    if (text != s_last) {
        s_last = text;
        slv_log("%s\n", t != NULL ? t : "?");
    }
    return 0;
}

static script_native_fn s_natives[SCRIPT_NATIVE_COUNT] = {
    [SCRIPT_NATIVE_DEBUG_PRINT] = native_debug_print
};
static u32 s_native_missing[SCRIPT_NATIVE_COUNT];  /* calls to functions not done */
static u32 s_objects[SCRIPT_OBJECT_KINDS];
static u8 *s_heap[SCRIPT_HEAP_BLOCKS];
static u32 s_heap_size[SCRIPT_HEAP_BLOCKS];

#define ERRORS_LOGGED 3     /* a script's errors logged, at most */

/* The interpreter's state: silver.exe keeps it in globals. */
static struct vm_state {
    struct script *script;      /* 0x00691A10 */
    int returning;              /* 0x00691A14 */
    int to_float;               /* 0x00691A18 */
    int depth;                  /* 0x0056825C */
    int switch_top;             /* 0x00568258 */
    int breaking;               /* 0x00568254: frames still to leave */
    u32 switch_end[SWITCH_STACK / 2];
    int switch_depth[SWITCH_STACK / 2];
    int error;
} vm;

/* ---- memory ----------------------------------------------------------- */

u32 script_heap_new(u32 size)
{
    u32 i;

    if (size == 0 || size > (1u << SCRIPT_HEAP_BLOCK_BITS)) {
        return 0;
    }
    for (i = 0; i < SCRIPT_HEAP_BLOCKS && s_heap[i] != NULL; i++) {
    }
    if (i == SCRIPT_HEAP_BLOCKS) {
        return 0;
    }
    s_heap[i] = slv_alloc(size);
    memset(s_heap[i], 0, size);
    s_heap_size[i] = size;
    return SCRIPT_HEAP_BASE + (i << SCRIPT_HEAP_BLOCK_BITS);
}

void script_heap_free(u32 address)
{
    u32 i = (address - SCRIPT_HEAP_BASE) >> SCRIPT_HEAP_BLOCK_BITS;

    if (address >= SCRIPT_HEAP_BASE && i < SCRIPT_HEAP_BLOCKS) {
        free(s_heap[i]);
        s_heap[i] = NULL;
        s_heap_size[i] = 0;
    }
}

static u8 *heap_memory(u32 address, u32 size)
{
    u32 i = (address - SCRIPT_HEAP_BASE) >> SCRIPT_HEAP_BLOCK_BITS;
    u32 offset = address & ((1u << SCRIPT_HEAP_BLOCK_BITS) - 1);

    if (i >= SCRIPT_HEAP_BLOCKS || s_heap[i] == NULL || offset > s_heap_size[i]
        || size > s_heap_size[i] - offset) {
        return NULL;
    }
    return s_heap[i] + offset;
}

u8 *script_memory(u32 address, u32 size)
{
    u32 slot, offset;
    struct script *s;

    if (address >= SCRIPT_HEAP_BASE && address < SCRIPT_NATIVE_ADDR) {
        return heap_memory(address, size);
    }
    if (address < SCRIPT_ADDR_BASE) {
        return NULL;
    }
    slot = (address - SCRIPT_ADDR_BASE) >> SCRIPT_ADDR_WINDOW_BITS;
    offset = address & WINDOW_MASK;
    if (slot >= SCRIPT_MAX_LOADED || (s = s_loaded[slot]) == NULL || offset > s->size
        || size > s->size - offset) {
        return NULL;
    }
    return s->bytes + offset;
}

const char *script_string(u32 address)
{
    u8 *p = script_memory(address, 1);
    u32 slot;

    if (p == NULL) {
        return NULL;
    }
    if (address >= SCRIPT_HEAP_BASE) {
        u32 i = (address - SCRIPT_HEAP_BASE) >> SCRIPT_HEAP_BLOCK_BITS;
        u32 offset = address & ((1u << SCRIPT_HEAP_BLOCK_BITS) - 1);

        return memchr(p, 0, s_heap_size[i] - offset) != NULL ? (const char *)p : NULL;
    }
    slot = (address - SCRIPT_ADDR_BASE) >> SCRIPT_ADDR_WINDOW_BITS;
    if (memchr(p, 0, s_loaded[slot]->size - (address & WINDOW_MASK)) == NULL) {
        return NULL;
    }
    return (const char *)p;
}

s32 script_variable(int index)
{
    return index >= 0 && index < SCRIPT_VARIABLE_COUNT ? (s32)rd_u32(s_variables[index]) : 0;
}

void script_set_variable(int index, s32 value)
{
    if (index >= 0 && index < SCRIPT_VARIABLE_COUNT) {
        wr_u32(s_variables[index], (u32)value);
    }
}

void script_set_object(int kind, u32 address)
{
    if (kind >= 0 && kind < SCRIPT_OBJECT_KINDS) {
        s_objects[kind] = address;
    }
}

void script_set_native(int id, script_native_fn fn)
{
    if (id >= 0 && id < SCRIPT_NATIVE_COUNT) {
        s_natives[id] = fn;
    }
}

/* ---- loading ---------------------------------------------------------- */

static u32 sum_bytes(const u8 *p, size_t size)
{
    u32 sum = 0;

    while (size-- > 0) {
        sum += *p++;
    }
    return sum;
}

static int bad(const char *name, const char *why)
{
    slv_log("script %s: %s\n", name, why);
    return 0;
}

/* silver.exe 0x004F8CC8 script_load, 0x004F8AC8 script_relocate */
int script_load(struct script *script, const char *name)
{
    size_t file_size = 0;
    u8 *file = slv_load_file(name, &file_size);
    u32 relocs, reloc_table, i;
    int slot;

    memset(script, 0, sizeof(*script));
    script->slot = -1;
    if (file == NULL) {
        return 0;
    }
    snprintf(script->name, sizeof(script->name), "%s", name);
    if (file_size < 4 + SCRIPT_HEADER_SIZE) {
        free(file);
        return bad(name, "too short");
    }
    script->size = (u32)file_size - 4;
    if (rd_u32(file) != sum_bytes(file + 4, script->size)) {
        free(file);
        return bad(name, "checksum");
    }
    script->bytes = slv_alloc(script->size);
    memcpy(script->bytes, file + 4, script->size);
    free(file);

    script->entry_count = (int)rd_u32(script->bytes);
    script->code = rd_u32(script->bytes + 4);
    script->entries = rd_u32(script->bytes + 8);
    script->data_size = rd_u32(script->bytes + 12);
    script->data = rd_u32(script->bytes + 16);
    relocs = rd_u32(script->bytes + 20);
    reloc_table = rd_u32(script->bytes + 24);
    if (rd_u32(script->bytes + 28) != script->size || script->code != SCRIPT_HEADER_SIZE
        || script->data < script->code || script->data > script->size
        || script->data_size > script->size - script->data
        || script->entries > script->size
        || (u32)script->entry_count > (script->size - script->entries) / 4
        || reloc_table > script->size || relocs > (script->size - reloc_table) / 4) {
        script_free(script);
        return bad(name, "header");
    }

    for (slot = 0; slot < SCRIPT_MAX_LOADED && s_loaded[slot] != NULL; slot++) {
    }
    if (slot == SCRIPT_MAX_LOADED) {
        script_free(script);
        return bad(name, "too many scripts loaded");
    }
    script->slot = slot;
    script->address = SCRIPT_ADDR_BASE + ((u32)slot << SCRIPT_ADDR_WINDOW_BITS);

    /* Entries become code addresses. */
    for (i = 0; i < (u32)script->entry_count; i++) {
        u8 *p = script->bytes + script->entries + 4 * i;
        u32 at = script->code + 4 * rd_u32(p);

        if (at >= script->data) {
            script_free(script);
            return bad(name, "entry outside the code");
        }
        wr_u32(p, script->address + at);
    }
    for (i = 0; i < relocs; i++) {
        u32 r = rd_u32(script->bytes + reloc_table + 4 * i);
        u32 at = ((r & RELOC_IN_DATA) ? script->data : script->code) + 4 * (r & RELOC_INDEX);
        u32 base = (r & RELOC_TO_DATA) ? script->data : script->code;
        u32 target;

        if (at > script->size - 4) {
            script_free(script);
            return bad(name, "relocation outside the script");
        }
        target = base + 4 * rd_u32(script->bytes + at);
        wr_u32(script->bytes + at, script->address + target);
    }
    s_loaded[slot] = script;
    return 1;
}

/* silver.exe 0x004F82C0 script_free */
void script_free(struct script *script)
{
    if (script->slot >= 0 && s_loaded[script->slot] == script) {
        s_loaded[script->slot] = NULL;
    }
    free(script->bytes);
    memset(script, 0, sizeof(*script));
    script->slot = -1;
}

/* ---- running ---------------------------------------------------------- */

static void fail(const char *what, s32 value)
{
    if (!vm.error && vm.script != NULL && vm.script->errors_logged < ERRORS_LOGGED) {
        vm.script->errors_logged++;
        slv_log("script %s: %s %d%s\n", vm.script->name, what, (int)value,
                vm.script->errors_logged == ERRORS_LOGGED ? " (no more errors logged)" : "");
    }
    vm.error = 1;
    vm.returning = 1;
}

/* The code word at a script address; 0 and an error past the code. */
static s32 word(u32 address, int index)
{
    u8 *p = script_memory(address + 4 * (u32)index, 4);

    if (p == NULL) {
        fail("code outside the script at", (s32)address);
        return 0;
    }
    return (s32)rd_u32(p);
}

static s32 read_sized(const u8 *p, s32 size)
{
    if (size == 1) {
        return (s8)p[0];
    }
    if (size == 2) {
        return (s16)rd_u16(p);
    }
    return (s32)rd_u32(p);
}

static void write_sized(u8 *p, s32 size, s32 value)
{
    if (size == 1) {
        p[0] = (u8)value;
    } else if (size == 2) {
        wr_u16(p, (u16)value);
    } else {
        wr_u32(p, (u32)value);
    }
}

static u8 *variable_at(s32 index)
{
    if (index < 0 || index >= SCRIPT_VARIABLE_COUNT) {
        fail("no engine variable", index);
        return NULL;
    }
    return s_variables[index];
}

/* The pointer at the running object's +offset; 0 when there is none. */
static u32 object_pointer(u32 offset)
{
    u8 *p = script_memory((u32)script_variable(SCRIPT_VAR_OBJECT) + offset, 4);

    return p != NULL ? rd_u32(p) : 0;
}

/* silver.exe 0x004F80E8 script_object_base */
static u32 object_base(s32 kind)
{
    u32 object = (u32)script_variable(SCRIPT_VAR_OBJECT);

    switch (kind) {
    case 0:
    case 7: return object;
    case 12: return object != 0 ? object + 0x64 : 0;
    case 1:
    case 11: return object_pointer(0x64);
    case 3: return object_pointer(0x6C);
    case 4: return object_pointer(0x70);
    case 5: return object_pointer(0x7C);
    case 6: return object_pointer(0x80);
    case 10: return object_pointer(0xD8);
    case SCRIPT_OBJECT_PLACE:
    case SCRIPT_OBJECT_8:
    case SCRIPT_OBJECT_SCENE: return s_objects[kind];
    default: return 0;
    }
}

/* A SCRIPT_LABEL_FIELD's bytes. */
static u8 *field_at(s32 kind, s32 offset, s32 size)
{
    u32 base = object_base(kind);
    u8 *p;

    if (base == 0) {
        fail("no engine object for field kind", kind);
        return NULL;
    }
    p = script_memory(base + (u32)offset, size == 1 || size == 2 ? (u32)size : 4);
    if (p == NULL) {
        fail("field outside its object, offset", offset);
    }
    return p;
}

static u8 *data_word(u32 address)
{
    u8 *p = script_memory(address, 4);

    if (p == NULL) {
        fail("data outside the scripts at", (s32)address);
    }
    return p;
}

/* silver.exe 0x00403AB0 script_call_native */
static s32 call_native(s32 id, const s32 *args)
{
    if (id < 0) {
        fail("no engine function", id);
        return 0;
    }
    if (id >= SCRIPT_NATIVE_COUNT) {
        /* The Steam release's scripts call functions its own program
         * added (308 and up). */
        slv_log("script %s: engine function %d is not in the CD program\n", vm.script->name,
                (int)id);
        return 0;
    }
    if (s_natives[id] == NULL) {
        if (s_native_missing[id]++ == 0) {
            slv_log("script %s: engine function %d not done yet\n", vm.script->name, (int)id);
        }
        return 0;
    }
    return s_natives[id](args[0], args[1], args[2], args[3]);
}

static s32 evaluate(u32 *pc);

/* The arguments of a native call, then the call. */
static s32 native(u32 *pc, s32 id, s32 count)
{
    s32 args[SCRIPT_NATIVE_ARGS] = { 0, 0, 0, 0 };
    s32 i;

    for (i = 0; i < count; i++) {
        s32 v = evaluate(pc);

        if (i < SCRIPT_NATIVE_ARGS) {
            args[i] = v;
        }
    }
    if (count > SCRIPT_NATIVE_ARGS) {
        fail("too many arguments:", count);
        return 0;
    }
    return call_native(id, args);
}

/* silver.exe 0x004F87E8 script_operate */
static s32 operate(s32 a, s32 b, s32 type, s32 op)
{
    if (type == SCRIPT_TOKEN_COMPARE) {
        switch (op) {
        case CMP_LESS_EQUAL: return a <= b;
        case CMP_GREATER_EQUAL: return a >= b;
        case CMP_EQUAL: return a == b;
        case CMP_NOT_EQUAL: return a != b;
        case CMP_LESS: return a < b;
        case CMP_GREATER: return a > b;
        default: break;
        }
    }
    if (type == SCRIPT_TOKEN_COMPARE || type == SCRIPT_TOKEN_LOGIC) {
        switch (op) {
        case LOGIC_AND: return a != 0 && b != 0;
        case LOGIC_OR: return a != 0 || b != 0;
        case LOGIC_NOT: return a == 0;
        default: break;
        }
    } else if (type != SCRIPT_TOKEN_ARITHMETIC) {
        return 0;
    }
    switch (op) {
    case OP_ADD: return (s32)((u32)a + (u32)b);
    case OP_SUBTRACT: return (s32)((u32)a - (u32)b);
    case OP_MULTIPLY: return (s32)((u32)a * (u32)b);
    case OP_DIVIDE:
    case OP_MODULO:
        if (b == 0) {
            fail("division by zero", 0);
            return 0;
        }
        if (a == INT32_MIN && b == -1) {
            return op == OP_DIVIDE ? a : 0;
        }
        return op == OP_DIVIDE ? a / b : a % b;
    case OP_OR: return a | b;
    case OP_AND: return a & b;
    case OP_XOR: return a ^ b;
    case OP_SHIFT_LEFT: return (s32)((u32)a << (b & 31));
    case OP_SHIFT_RIGHT: return slv_sar(a, b & 31);
    default: return 0;
    }
}

/* silver.exe 0x004F902C script_modify */
static s32 modify(s32 value, u32 modifier)
{
    switch (modifier) {
    case 0: return value;
    case MODIFIER_NEGATE: return (s32)(0u - (u32)value);
    case MODIFIER_NOT: return value == 0;
    case MODIFIER_COMPLEMENT: return ~value;
    default:
        fail("unknown label modifier", (s32)modifier);
        return value;
    }
}

/* A label's value in an expression; *pc past it. */
static s32 label_value(u32 *pc)
{
    u32 node = *pc;
    s32 kind = word(node, 1) & 0xFFFF;

    switch (kind) {
    case SCRIPT_LABEL_VARIABLE: {
        u8 *p = variable_at(word(node, 3));

        *pc += 20;
        return p != NULL ? read_sized(p, word(node, 4)) : 0;
    }
    case SCRIPT_LABEL_FIELD: {
        u8 *p = field_at(word(node, 2), word(node, 3), word(node, 4));

        *pc += 20;
        return p != NULL ? read_sized(p, word(node, 4)) : 0;
    }
    case SCRIPT_LABEL_ARRAY: {
        u8 *p;
        s32 index;

        *pc += 12;
        index = evaluate(pc);
        p = data_word((u32)word(node, 2) + 4 * (u32)index);
        return p != NULL ? (s32)rd_u32(p) : 0;
    }
    case SCRIPT_LABEL_ADDRESS:
        *pc += 12;
        return word(node, 2);
    case SCRIPT_LABEL_DATA: {
        u8 *p = data_word((u32)word(node, 2));

        *pc += 12;
        return p != NULL ? (s32)rd_u32(p) : 0;
    }
    case SCRIPT_LABEL_NATIVE:
        *pc += 16;
        return native(pc, word(node, 2), word(node, 3));
    case SCRIPT_LABEL_NATIVE_ADDRESS:
        *pc += 16;
        return (s32)(SCRIPT_NATIVE_ADDR | (u32)word(node, 2));
    default:
        fail("label kind not allowed in an expression:", kind);
        return 0;
    }
}

/* silver.exe 0x004F82E8 script_evaluate */
static s32 evaluate(u32 *pc)
{
    u32 header = *pc;
    s32 count = word(header, 1), i;
    s32 value[2] = { 0, 0 };
    s32 op_type = 0, op = 0;
    int have_op = 0, current = 0;

    if (word(header, 0) != SCRIPT_TOKEN_EXPRESSION) {
        fail("expression expected, token", word(header, 0));
        return 0;
    }
    *pc += 8;
    for (i = 0; i < count && !vm.error; i++) {
        u32 token = *pc;
        s32 type = word(token, 0);

        switch (type) {
        case SCRIPT_TOKEN_ARITHMETIC:
        case SCRIPT_TOKEN_COMPARE:
            op_type = type;
            op = word(token, 1);
            have_op = 1;
            *pc += 8;
            continue;
        case SCRIPT_TOKEN_LOGIC:
            op_type = type;
            op = word(token, 1);
            have_op = 1;
            *pc += 8;
            value[current] = evaluate(pc);
            break;
        case SCRIPT_TOKEN_LABEL:
            value[current] = label_value(pc);
            value[current] = modify(value[current], (u32)word(token, 1) & MODIFIER_MASK);
            break;
        case SCRIPT_TOKEN_CONSTANT:
            value[current] = word(token, 1);
            *pc += 8;
            break;
        case SCRIPT_TOKEN_KEYWORD:
            *pc += 8;
            if (word(token, 1) == SCRIPT_KEYWORD_FLOAT) {
                vm.to_float = 1;
            } else {
                fail("keyword in an expression:", word(token, 1));
            }
            continue;
        default:
            fail("illegal token in an expression:", type);
            return 0;
        }
        /* A unary logic operator (!) applies to the operand before it
         * is paired. */
        if (!(have_op && op_type == SCRIPT_TOKEN_LOGIC && op == LOGIC_NOT)) {
            current = (current + 1) & 1;
        }
        if (current == 0) {
            if (!have_op) {
                fail("two operands without an operator", 0);
                return 0;
            }
            value[0] = operate(value[0], value[1], op_type, op);
            current = 1;
            have_op = 0;
        }
    }
    if (vm.to_float) { /* silver.exe 0x004F9000: fild, fstp; the flag is global */
        float f = (float)value[0];
        u32 bits;

        memcpy(&bits, &f, sizeof(bits));
        value[0] = (s32)bits;
        vm.to_float = 0;
    }
    return value[0];
}

/* silver.exe 0x004F8010 script_assign: the new value, the operand read from *pc. */
static s32 assign(s32 op, s32 old, u32 *pc)
{
    switch (op) {
    case ASSIGN_INCREMENT: return (s32)((u32)old + 1);
    case ASSIGN_DECREMENT: return (s32)((u32)old - 1);
    case ASSIGN_SET: return evaluate(pc);
    case ASSIGN_ADD: return (s32)((u32)old + (u32)evaluate(pc));
    case ASSIGN_SUBTRACT: return (s32)((u32)old - (u32)evaluate(pc));
    case ASSIGN_OR: return old | evaluate(pc);
    case ASSIGN_AND: return old & evaluate(pc);
    default: return 0;
    }
}

/* The assignment operator token after a label; *pc past it. */
static s32 assign_op(u32 *pc)
{
    s32 op = word(*pc, 1);

    *pc += 8;
    return op;
}

static void run_block(u32 *pc);

/* A label statement. */
static void label_statement(u32 *pc)
{
    u32 node = *pc;
    s32 kind = word(node, 1);

    switch (kind) {
    case SCRIPT_LABEL_CALL: {
        s32 entry = word(node, 2);
        u8 *target = entry >= 0 && entry < vm.script->entry_count
                         ? vm.script->bytes + vm.script->entries + 4 * (u32)entry
                         : NULL;

        if (target == NULL) {
            fail("no entry", entry);
            return;
        }
        *pc = rd_u32(target);
        run_block(pc);
        vm.returning = vm.error;
        *pc = node + 12;
        break;
    }
    case SCRIPT_LABEL_NATIVE:
        *pc += 16;
        native(pc, word(node, 2), word(node, 3));
        break;
    case SCRIPT_LABEL_VARIABLE: {
        u8 *p = variable_at(word(node, 3));
        s32 size = word(node, 4), op, v;

        *pc += 20;
        op = assign_op(pc);
        if (p == NULL) {
            return;
        }
        v = assign(op, read_sized(p, size), pc);
        write_sized(p, size, v);
        break;
    }
    case SCRIPT_LABEL_FIELD: {
        u8 *p = field_at(word(node, 2), word(node, 3), word(node, 4));
        s32 size = word(node, 4), op, v;

        *pc += 20;
        op = assign_op(pc);
        if (p == NULL) {
            return;
        }
        v = assign(op, read_sized(p, size), pc);
        write_sized(p, size, v);
        break;
    }
    case SCRIPT_LABEL_DATA: {
        u8 *p = data_word((u32)word(node, 2));
        s32 op;

        *pc += 12;
        op = assign_op(pc);
        if (p != NULL) {
            wr_u32(p, (u32)assign(op, (s32)rd_u32(p), pc));
        }
        break;
    }
    case SCRIPT_LABEL_ARRAY: {
        s32 index, op;
        u8 *p;

        *pc += 12;
        index = evaluate(pc);
        p = data_word((u32)word(node, 2) + 4 * (u32)index);
        op = assign_op(pc);
        if (p != NULL) {
            wr_u32(p, (u32)assign(op, (s32)rd_u32(p), pc));
        }
        break;
    }
    case SCRIPT_LABEL_ADDRESS:
        fail("assigning to a constant", 0);
        break;
    default:
        fail("unknown label kind", kind);
        break;
    }
}

/* Skips the block at *pc. */
static void skip_block(u32 *pc)
{
    *pc += 4 * (u32)word(*pc, 1);
}

/* Runs the block at *pc as the original's if and while do; 1 when a
 * break is leaving frames (the caller leaves too). */
static int nested_block(u32 *pc)
{
    run_block(pc);
    if (vm.breaking != 0) {
        vm.depth--;
        vm.breaking--;
        return 1;
    }
    return 0;
}

/* silver.exe 0x004F7800 script_run_block */
static void run_block(u32 *pc)
{
    int saved_switch = vm.switch_top;
    int last_if = 1;
    u32 end = 0;

    vm.depth++;
    vm.to_float = 0;
    while (*pc != end && !vm.returning) {
        u32 node = *pc;
        s32 token = word(node, 0);

        if (vm.error) {
            break;
        }
        if (token == SCRIPT_TOKEN_BLOCK) {
            /* A block's start, also met in the middle of one
             * (BLACK_IN.SCT): its end becomes the end. */
            end = node + 4 * (u32)word(node, 1);
            *pc += 8;
            continue;
        }
        if (token == SCRIPT_TOKEN_LABEL) {
            label_statement(pc);
            continue;
        }
        if (token != SCRIPT_TOKEN_KEYWORD) {
            fail("unknown statement token", token);
            break;
        }
        switch (word(node, 1)) {
        case SCRIPT_KEYWORD_IF:
            *pc += 8;
            last_if = evaluate(pc);
            if (last_if) {
                if (nested_block(pc)) {
                    return;
                }
            } else {
                skip_block(pc);
            }
            break;
        case SCRIPT_KEYWORD_ELSE:
            *pc += 8;
            if (last_if == 0) {
                if (nested_block(pc)) {
                    return;
                }
            } else {
                skip_block(pc);
            }
            last_if = 1;
            break;
        case SCRIPT_KEYWORD_RETURN:
            vm.returning = 1;
            break;
        case SCRIPT_KEYWORD_WHILE: {
            u32 condition;
            int guard = WHILE_LIMIT;

            *pc += 8;
            condition = *pc;
            for (;;) {
                if (evaluate(pc) == 0 || vm.error) {
                    skip_block(pc);
                    break;
                }
                if (nested_block(pc)) {
                    return;
                }
                *pc = condition;
                if (--guard == -1) {
                    fail("timed out in a while loop", 0);
                    break;
                }
            }
            break;
        }
        case SCRIPT_KEYWORD_BREAK:
            vm.switch_top -= 2;
            if (vm.switch_top < 0) {
                fail("switch stack under flow", 0);
                vm.switch_top = 0;
                break;
            }
            *pc = vm.switch_end[vm.switch_top / 2];
            if (vm.switch_depth[vm.switch_top / 2] != vm.depth) {
                vm.breaking = vm.depth - vm.switch_depth[vm.switch_top / 2];
                vm.depth--;
                vm.breaking--;
                return;
            }
            break;
        case SCRIPT_KEYWORD_SWITCH: {
            s32 value, count, i;
            u32 block;

            if (vm.switch_top >= SWITCH_STACK) {
                fail("switch stack overflow", 0);
                break;
            }
            *pc += 4 * SCRIPT_SWITCH_WORDS;
            value = evaluate(pc);
            block = *pc;
            vm.switch_end[vm.switch_top / 2] = block + 4 * (u32)word(block, 1);
            vm.switch_depth[vm.switch_top / 2] = vm.depth;
            vm.switch_top += 2;
            count = word(node, 2);
            for (i = 0; i < count && i < SCRIPT_SWITCH_CASES; i++) {
                if (word(node, 4 + i) == value) {
                    *pc = node + (u32)word(node, 4 + SCRIPT_SWITCH_CASES + i);
                    break;
                }
            }
            if (i == count) {
                if (word(node, 3) != -1) {
                    *pc = node + (u32)word(node, 3);
                } else {
                    *pc = vm.switch_end[(vm.switch_top - 2) / 2];
                }
            }
            break;
        }
        default:
            fail("unknown keyword", word(node, 1));
            break;
        }
    }
    *pc = end;
    vm.switch_top = saved_switch;
    vm.depth--;
}

/* silver.exe 0x004F8C44 script_run */
int script_run(struct script *script, int entry)
{
    u32 pc;
    int ok;
    struct vm_state outer;

    if (entry < 0 || entry >= script->entry_count) {
        slv_log("script %s: no entry %d (%d in the file)\n", script->name, entry + 1,
                script->entry_count);
        return 0;
    }
    /* An engine function may run another script in the middle of one
     * (a character's, from engine function 147). The original's block
     * runner (0x004F7800) is given its script, so the outer one goes on
     * where it was: here the outer state is put back. */
    outer = vm;
    memset(&vm, 0, sizeof(vm));
    vm.script = script;
    pc = rd_u32(script->bytes + script->entries + 4 * (u32)entry);
    run_block(&pc);
    ok = !vm.error;
    vm = outer;
    return ok;
}

/* ---- checking --------------------------------------------------------- */

/* Decodes without running: every statement and expression must end in
 * the code. Returns the next word index, or -1. */
struct walker {
    const struct script *script;
    s32 first, last;            /* the code's word indexes */
    int statements;
    int later_natives;          /* calls past the CD program's table */
};

static int s_later_natives;

static s32 code_word(const struct walker *w, s32 at)
{
    if (at < 0 || at >= w->last) {
        return INT32_MIN;
    }
    return (s32)rd_u32(w->script->bytes + w->script->code + 4 * (u32)at);
}

static s32 walk_expression(struct walker *w, s32 at);

static s32 walk_label_value(struct walker *w, s32 at)
{
    switch (code_word(w, at + 1) & 0xFFFF) {
    case SCRIPT_LABEL_VARIABLE:
    case SCRIPT_LABEL_FIELD:
        return at + 5;
    case SCRIPT_LABEL_ARRAY:
        return walk_expression(w, at + 3);
    case SCRIPT_LABEL_ADDRESS:
    case SCRIPT_LABEL_DATA:
        return at + 3;
    case SCRIPT_LABEL_NATIVE_ADDRESS:
        return at + 4;
    case SCRIPT_LABEL_NATIVE: {
        s32 n = code_word(w, at + 3), i;

        if (code_word(w, at + 2) < 0 || n < 0 || n > SCRIPT_NATIVE_ARGS) {
            return -1;
        }
        if (code_word(w, at + 2) >= SCRIPT_NATIVE_COUNT) {
            w->later_natives++;
        }
        at += 4;
        for (i = 0; i < n && at >= 0; i++) {
            at = walk_expression(w, at);
        }
        return at;
    }
    default:
        return -1;
    }
}

static s32 walk_expression(struct walker *w, s32 at)
{
    s32 n, i;

    if (at < 0 || code_word(w, at) != SCRIPT_TOKEN_EXPRESSION) {
        return -1;
    }
    n = code_word(w, at + 1);
    at += 2;
    for (i = 0; i < n && at >= 0; i++) {
        switch (code_word(w, at)) {
        case SCRIPT_TOKEN_LABEL: at = walk_label_value(w, at); break;
        case SCRIPT_TOKEN_CONSTANT:
        case SCRIPT_TOKEN_ARITHMETIC:
        case SCRIPT_TOKEN_COMPARE: at += 2; break;
        case SCRIPT_TOKEN_LOGIC: at = walk_expression(w, at + 2); break;
        case SCRIPT_TOKEN_KEYWORD:
            at = code_word(w, at + 1) == SCRIPT_KEYWORD_FLOAT ? at + 2 : -1;
            break;
        default: return -1;
        }
    }
    return at;
}

static s32 walk_assignment(struct walker *w, s32 at)
{
    s32 op;

    if (at < 0 || code_word(w, at) != SCRIPT_TOKEN_ASSIGN) {
        return -1;
    }
    op = code_word(w, at + 1);
    if (op < ASSIGN_INCREMENT || op > ASSIGN_AND) {
        return -1;
    }
    return op >= ASSIGN_SET ? walk_expression(w, at + 2) : at + 2;
}

static s32 walk_block(struct walker *w, s32 at);

static s32 walk_statement(struct walker *w, s32 at, s32 *end)
{
    s32 token = code_word(w, at), kind = code_word(w, at + 1);

    w->statements++;
    if (token == SCRIPT_TOKEN_BLOCK) {
        /* A block's start in the middle of one: the new end. */
        *end = at + kind;
        return at + 2;
    }
    if (token == SCRIPT_TOKEN_LABEL) {
        switch (kind) {
        case SCRIPT_LABEL_CALL: {
            s32 entry = code_word(w, at + 2);

            return entry >= 0 && entry < w->script->entry_count ? at + 3 : -1;
        }
        case SCRIPT_LABEL_NATIVE: return walk_label_value(w, at);
        case SCRIPT_LABEL_VARIABLE:
        case SCRIPT_LABEL_FIELD: return walk_assignment(w, at + 5);
        case SCRIPT_LABEL_DATA: return walk_assignment(w, at + 3);
        case SCRIPT_LABEL_ARRAY: return walk_assignment(w, walk_expression(w, at + 3));
        default: return -1;
        }
    }
    if (token == SCRIPT_TOKEN_KEYWORD) {
        switch (kind) {
        case SCRIPT_KEYWORD_IF:
        case SCRIPT_KEYWORD_WHILE: return walk_block(w, walk_expression(w, at + 2));
        case SCRIPT_KEYWORD_ELSE: return walk_block(w, at + 2);
        case SCRIPT_KEYWORD_RETURN:
        case SCRIPT_KEYWORD_BREAK: return at + 2;
        case SCRIPT_KEYWORD_SWITCH: {
            s32 n = code_word(w, at + 2), i, block, block_end;

            if (n < 0 || n > SCRIPT_SWITCH_CASES) {
                return -1;
            }
            block = walk_expression(w, at + SCRIPT_SWITCH_WORDS);
            if (block < 0) {
                return -1;
            }
            block_end = block + code_word(w, block + 1);
            /* Every case lands inside the switch's block. */
            for (i = 0; i < n; i++) {
                s32 target = at + code_word(w, at + 4 + SCRIPT_SWITCH_CASES + i) / 4;

                if (target < block + 2 || target > block_end) {
                    return -1;
                }
            }
            return walk_block(w, block);
        }
        default: return -1;
        }
    }
    return -1;
}

static s32 walk_block(struct walker *w, s32 at)
{
    s32 end;

    if (at < 0 || code_word(w, at) != SCRIPT_TOKEN_BLOCK) {
        return -1;
    }
    end = at + code_word(w, at + 1);
    if (end > w->last) {
        return -1;
    }
    at += 2;
    while (at >= 0 && at < end) {
        at = walk_statement(w, at, &end);
    }
    return at == end ? at : -1;
}

int script_check(const struct script *script)
{
    struct walker w;
    int i;

    w.script = script;
    w.first = 0;
    w.last = (s32)((script->data - script->code) / 4);
    w.statements = 0;
    w.later_natives = 0;
    for (i = 0; i < script->entry_count; i++) {
        u32 address = rd_u32(script->bytes + script->entries + 4 * (u32)i);
        s32 at = (s32)((address - script->address - script->code) / 4);

        if (walk_block(&w, at) < 0) {
            slv_log("script %s: entry %d does not decode\n", script->name, i);
            return 0;
        }
    }
    s_later_natives += w.later_natives;
    return 1;
}

/* An older script layout (no checksum word; its first word is the entry
 * count and its size field is the file's): chars/Bigswamp/SWAMPY.SCT. */
static int is_old_layout(const char *name)
{
    size_t size = 0;
    u8 *file = slv_load_file(name, &size);
    int old = file != NULL && size >= SCRIPT_HEADER_SIZE && rd_u32(file + 4) == SCRIPT_HEADER_SIZE
              && rd_u32(file + 28) == size;

    free(file);
    return old;
}

int script_check_all(void)
{
    static const char *const tops[] = { "chars", "levels", "sprites", "sound" };
    int total = 0, damaged = 0, old = 0, entries = 0, i;
    struct datafiles list;
    size_t t;

    memset(&list, 0, sizeof(list));
    for (t = 0; t < sizeof(tops) / sizeof(tops[0]); t++) {
        datafiles_find(&list, tops[t], ".sct", 3);
    }
    for (i = 0; i < list.count; i++) {
        struct script script;

        total++;
        if (!script_load(&script, list.name[i])) {
            if (is_old_layout(list.name[i])) {
                printf("%-48s old layout, not loaded by the game\n", list.name[i]);
                old++;
            } else {
                printf("%-48s damaged\n", list.name[i]);
                damaged++;
            }
            continue;
        }
        if (script_check(&script)) {
            printf("%-48s %3d entries %6u code bytes %6u data bytes\n", list.name[i],
                   script.entry_count, (unsigned)(script.data - script.code), (unsigned)script.data_size);
            entries += script.entry_count;
        } else {
            printf("%-48s damaged\n", list.name[i]);
            damaged++;
        }
        script_free(&script);
    }
    datafiles_free(&list);
    fprintf(stderr, "%d scripts, %d entries, %d damaged, %d old", total, entries, damaged, old);
    if (s_later_natives > 0) {
        fprintf(stderr, ", %d calls to engine functions the CD program does not have",
                s_later_natives);
    }
    fprintf(stderr, "\n");
    return total > 0 && damaged == 0 ? 0 : 1;
}

s32 script_call(int id, s32 a, s32 b, s32 c, s32 d)
{
    if (id < 0 || id >= SCRIPT_NATIVE_COUNT) {
        return 0;
    }
    if (s_natives[id] == NULL) {
        if (s_native_missing[id]++ == 0) {
            slv_log("engine function %d not done yet (called by the engine)\n", id);
        }
        return 0;
    }
    return s_natives[id](a, b, c, d);
}

u32 script_native_missing(int id)
{
    return id >= 0 && id < SCRIPT_NATIVE_COUNT ? s_native_missing[id] : 0;
}

/* ---- saved games -------------------------------------------------------- */

#define SAVE_VARS "VARS"
#define SAVE_HEAP "HEAP"
#define SAVE_SCRIPTS "SCRS"

void script_save(struct save_out *out)
{
    u32 i, n = 0;

    save_chunk_begin(out, SAVE_VARS);
    save_u32(out, SCRIPT_VARIABLE_COUNT);
    save_bytes(out, s_variables, sizeof(s_variables));
    save_u32(out, SCRIPT_OBJECT_KINDS);
    for (i = 0; i < SCRIPT_OBJECT_KINDS; i++) {
        save_u32(out, s_objects[i]);
    }
    save_chunk_end(out);

    save_chunk_begin(out, SAVE_HEAP);
    for (i = 0; i < SCRIPT_HEAP_BLOCKS; i++) {
        n += s_heap[i] != NULL;
    }
    save_u32(out, n);
    for (i = 0; i < SCRIPT_HEAP_BLOCKS; i++) {
        if (s_heap[i] != NULL) {
            save_u32(out, i);
            save_u32(out, s_heap_size[i]);
            save_bytes(out, s_heap[i], s_heap_size[i]);
        }
    }
    save_chunk_end(out);

    save_chunk_begin(out, SAVE_SCRIPTS);
    for (i = 0, n = 0; i < SCRIPT_MAX_LOADED; i++) {
        n += s_loaded[i] != NULL;
    }
    save_u32(out, n);
    for (i = 0; i < SCRIPT_MAX_LOADED; i++) {
        if (s_loaded[i] != NULL) {
            save_u32(out, i);
            save_string(out, s_loaded[i]->name);
            save_u32(out, s_loaded[i]->size);
            save_bytes(out, s_loaded[i]->bytes, s_loaded[i]->size);
        }
    }
    save_chunk_end(out);
}

int script_restore_memory(struct save_in *in)
{
    u32 i, n;

    if (!save_chunk(in, SAVE_VARS) || load_u32(in) != SCRIPT_VARIABLE_COUNT) {
        return 0;
    }
    load_bytes(in, s_variables, sizeof(s_variables));
    if (load_u32(in) != SCRIPT_OBJECT_KINDS) {
        return 0;
    }
    for (i = 0; i < SCRIPT_OBJECT_KINDS; i++) {
        s_objects[i] = load_u32(in);
    }

    if (!save_chunk(in, SAVE_HEAP)) {
        return 0;
    }
    for (i = 0; i < SCRIPT_HEAP_BLOCKS; i++) {
        free(s_heap[i]);
        s_heap[i] = NULL;
        s_heap_size[i] = 0;
    }
    n = load_count(in, SCRIPT_HEAP_BLOCKS);
    for (i = 0; i < n && !in->failed; i++) {
        u32 index = load_u32(in), size = load_u32(in);

        if (index >= SCRIPT_HEAP_BLOCKS || s_heap[index] != NULL || size == 0
            || size > (1u << SCRIPT_HEAP_BLOCK_BITS) || size > in->chunk_end - in->at) {
            in->failed = 1;
            break;
        }
        s_heap[index] = slv_alloc(size);
        s_heap_size[index] = size;
        load_bytes(in, s_heap[index], size);
    }
    return !in->failed;
}

/* Every script the save had, in its slot, with its bytes. The owners
 * have loaded them, anywhere: each is moved to its saved slot (the saved
 * bytes hold that slot's addresses). Scripts loaded but not in the save
 * are loaded again in the slots left. */
int script_restore_images(struct save_in *in)
{
    struct script *was[SCRIPT_MAX_LOADED], *claimed[SCRIPT_MAX_LOADED];
    u32 i, n, offsets[SCRIPT_MAX_LOADED], sizes[SCRIPT_MAX_LOADED];
    int j;

    if (!save_chunk(in, SAVE_SCRIPTS)) {
        return 0;
    }
    memcpy(was, s_loaded, sizeof(was));
    memset(claimed, 0, sizeof(claimed));
    n = load_count(in, SCRIPT_MAX_LOADED);
    for (i = 0; i < n && !in->failed; i++) {
        char name[sizeof(((struct script *)0)->name)];
        u32 slot = load_u32(in), size;

        load_string(in, name, sizeof(name));
        size = load_u32(in);
        if (in->failed || slot >= SCRIPT_MAX_LOADED || claimed[slot] != NULL
            || size > in->chunk_end - in->at) {
            in->failed = 1;
            break;
        }
        for (j = 0; j < SCRIPT_MAX_LOADED; j++) {
            if (was[j] != NULL && strcmp(was[j]->name, name) == 0 && was[j]->size == size) {
                break;
            }
        }
        if (j == SCRIPT_MAX_LOADED) {
            slv_log("save: the script %s is not loaded\n", name);
            in->failed = 1;
            break;
        }
        claimed[slot] = was[j];
        was[j] = NULL;
        offsets[slot] = in->at;
        sizes[slot] = size;
        in->at += size;
    }
    if (in->failed) {
        return 0;
    }
    memset(s_loaded, 0, sizeof(s_loaded));
    for (j = 0; j < SCRIPT_MAX_LOADED; j++) {
        struct script *s = claimed[j];

        if (s != NULL) {
            s->slot = j;
            s->address = SCRIPT_ADDR_BASE + ((u32)j << SCRIPT_ADDR_WINDOW_BITS);
            memcpy(s->bytes, in->data + offsets[j], sizes[j]);
            s_loaded[j] = s;
        }
    }
    for (j = 0; j < SCRIPT_MAX_LOADED; j++) {
        if (was[j] != NULL) {
            char name[sizeof(was[j]->name)];

            memcpy(name, was[j]->name, sizeof(name));
            was[j]->slot = -1;          /* already out of s_loaded */
            free(was[j]->bytes);
            if (!script_load(was[j], name)) {
                return 0;
            }
        }
    }
    return 1;
}
SLV_STATIC_ASSERT(SCRIPT_ADDR_BASE + ((u32)SCRIPT_MAX_LOADED << SCRIPT_ADDR_WINDOW_BITS) <= SCRIPT_HEAP_BASE,
                  script_windows_below_heap);
