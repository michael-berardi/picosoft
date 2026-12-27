/* ARM64 .pdata consists of pairs, not the x64 triples. Decode common
 * full-prologue frame recipes into a temporary context; never partially
 * mutate the caller's context on an unknown unwind opcode. */
static u64 arm_unwind(Module *m, u64 pc, u64 fe, u8 *ctx, u64 *data, u64 *frame) {
    u64 g[33], base = (u64)m->base;
    const u32 *e = (const u32 *)fe;
    if (!fe || fe - base > m->size - 8)
        return 0;
    memcpy(g, ctx + 8, sizeof g);
    u64 sp = g[31], handler = 0, hd = 0;
    u32 info = e[1];
    if (info & 3) {
        u32 bytes = (info >> 23) * 16, reg = (info >> 16) & 15, cr = (info >> 21) & 3;
        if ((info & 3) == 3 || cr > 1 || (info & 0xe000) || (info & (1 << 20)) || reg > 10)
            return 0;
        u32 saved = 8 * (reg + cr), aligned = (saved + 15) & ~15u;
        if (aligned > bytes)
            return 0;
        if (reg)
            memcpy(g + 19, (void *)(sp + bytes - aligned), reg * 8);
        if (cr)
            memcpy(g + 30, (void *)(sp + bytes - aligned + reg * 8), 8);
        sp += bytes;
    } else {
        if ((u64)info + 4 > m->size)
            return 0;
        const u32 *h = (const u32 *)(m->base + info);
        u32 words = *h >> 27, scopes = (*h >> 22) & 31;
        if (!words || (*h & 0xc0000))
            return 0;
        if (*h & (1 << 21))
            scopes = 0;
        if ((u64)info + 4 * (1 + scopes + words) > m->size)
            return 0;
        const u8 *p = (const u8 *)(h + 1 + scopes), *end = p + 4 * words;
        bool finished = false;
        while (p < end) {
            u32 op = *p++, reg = 0, count = 0, off = 0, bump = 0;
            if (op <= 31)
                bump = 16 * op;
            else if (op < 64) {
                reg = 19;
                count = 2;
                bump = 8 * (op & 31);
            } else if (op < 128) {
                reg = 29;
                count = 2;
                off = 8 * (op & 63);
            } else if (op < 192) {
                reg = 29;
                count = 2;
                bump = 8 * ((op & 63) + 1);
            } else if (op <= 0xd5 && p < end) {
                u32 x = *p++;
                if (op < 0xc8)
                    bump = 16 * ((op & 7) * 256 + x);
                else if (op < 0xd4) {
                    reg = 19 + 4 * (op & 3) + (x >> 6);
                    count = op < 0xd0 ? 2 : 1;
                    if (op >= 0xcc && op < 0xd0)
                        bump = 8 * ((x & 63) + 1);
                    else
                        off = 8 * (x & 63);
                } else {
                    reg = 19 + 8 * (op & 1) + (x >> 5);
                    count = 1;
                    bump = 8 * ((x & 31) + 1);
                }
            } else if (op == 0xe1)
                sp = g[29];
            else if (op == 0xe2 && p < end)
                sp = g[29] - 8 * (*p++);
            else if (op == 0xe3)
                continue;
            else if (op == 0xe4) {
                finished = true;
                break;
            } else
                return 0;
            if (reg + count > 31)
                return 0;
            if (count)
                memcpy(g + reg, (void *)(sp + off), 8 * count);
            sp += bump;
        }
        if (!finished || pc < base + e[0])
            return 0;
        if ((*h & (1 << 20)) && (u64)end - base + 4 <= m->size) {
            handler = base + *(const u32 *)end;
            hd = (u64)end + 4;
        }
    }
    *frame = g[31];
    *data = hd;
    g[31] = sp;
    g[32] = g[30];
    memcpy(ctx + 8, g, sizeof g);
    return handler;
}
