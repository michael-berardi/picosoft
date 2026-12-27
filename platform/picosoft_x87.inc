/* Hosts with binary64 long double need an explicit extended significand.
 * Normalize finite operands, keeping discarded low bits in a sticky bit. */
static X87 ext_image(X87 v) {
    if (!v.raw) { f80_put(v.v, &v.m, &v.e); v.raw = 1; }
    return v;
}
static X87 ext_make(u64 m, u16 e) { return (X87){f80_get(m,e),m,e,1}; }
static X87 ext_int(u64 n, bool neg) {
    int z = n ? __builtin_clzll(n) : 0;
    return ext_make(n << z, (neg ? 0x8000 : 0) | (n ? 16446-z : 0));
}
static u128 shr_sticky(u128 n, unsigned shift) {
    if (!shift) return n;
    return shift >= 128 ? !!n : (n >> shift) | !!(n << (128-shift));
}
static bool ext_up(Cpu *c, bool neg, u64 whole, u64 frac) {
    if (!frac) return false;
    c->fsw |= 0x20;
    switch ((c->fcw >> 10)&3) {
    case 0: return frac > (1ull<<63) || (frac == (1ull<<63) && (whole&1));
    case 1: return neg;
    case 2: return !neg;
    default: return false;
    }
}
static X87 ext_arith(Cpu *c, unsigned k, X87 a, X87 b) {
    a = ext_image(a); b = ext_image(b);
    if (k == 5 || k == 7) { X87 t = a; a = b; b = t; k--; }
    int x = a.e & 32767, y = b.e & 32767;
    if (x == 32767 || y == 32767 || !a.m || !b.m) {
        if (x != 32767 && y != 32767 && k < 6) {
            if (k == 4) { b.e ^= 0x8000; b.v = -b.v; }
            if (k == 1) return ext_make(0, (a.e^b.e)&0x8000);
            if (a.m || b.m) return a.m ? a : b;
        }
        return (X87){.v = farith(k,a.v,b.v)};
    }
    if (!x) x = 1;
    if (!y) y = 1;
    while (!(a.m>>63)) { a.m <<= 1; x--; }
    while (!(b.m>>63)) { b.m <<= 1; y--; }
    unsigned sign = (a.e^b.e)&0x8000;
    u128 v;
    if (k == 1) {
        v = (u128)a.m*b.m;
        x += y-16382;
    } else if (k == 6) {
        u128 n = (u128)a.m << 63;
        u128 rem = (n%b.m)<<64;
        v = (n/b.m)<<64 | (rem/b.m) | !!(rem%b.m);
        x += 16383-y;
    } else {
        if (k == 4) b.e ^= 0x8000;
        if (y > x || (x == y && b.m > a.m)) {
            X87 t = a; a = b; b = t;
            int z = x; x = y; y = z;
        }
        sign = a.e&0x8000;
        u128 small = shr_sticky((u128)b.m<<63, x-y);
        v = (u128)a.m<<63;
        v = ((a.e^b.e)&0x8000) ? v-small : v+small;
        if (!v) return ext_make(0, ((c->fcw>>10)&3)==1 ? 0x8000 : 0);
        x++;
    }
    while (!(v>>127)) { v <<= 1; x--; }
    if (x < 1) { v = shr_sticky(v,1-x); x = 0; }
    unsigned pc = (c->fcw>>8)&3, drop = pc==0 ? 40 : pc==2 ? 11 : 0;
    v = shr_sticky(v,drop);
    u64 m = v>>64;
    if (ext_up(c,sign,m,v) && ++m == (drop ? 1ull<<(64-drop) : 0)) {
        m = 1ull<<(63-drop); x++;
    }
    m <<= drop;
    if (!x && m>>63) x++;
    if (x >= 32767) { c->fsw |= 8; return ext_make(1ull<<63,sign|32767); }
    return ext_make(m,sign|x);
}
static u64 ext_magnitude(Cpu *c, X87 s) {
    s = ext_image(s);
    int shift = 16446 - (s.e & 32767);
    if (shift < 0) return UINT64_MAX;
    u128 v = shr_sticky((u128)s.m<<64,shift);
    return (v>>64) + ext_up(c,s.e>>15,v>>64,v);
}
static void ext_env(Cpu *c, u8 *p, bool save, bool regs, bool small) {
    u16 words[54] = {0};
    unsigned step = small ? 1 : 2, len = 14*step;
    u8 *data = (u8 *)words + len;
    len += regs ? 80 : 0;
    if (save) {
        words[0] = c->fcw; words[step] = fstatus(c);
        if (!small) words[1] = words[3] = words[5] = 0xffff;
        for (int i = 0; i < 8; i++) {
            X87 v = ext_image(*st(c,i));
            int phys = (c->top+i)&7, exp = v.e&32767;
            u16 tag = !(c->ftag & (1<<phys)) ? 3 : !exp && !v.m ? 1 : !exp || exp==32767 || !(v.m>>63) ? 2 : 0;
            words[2*step] |= tag << (2*phys);
            if (regs) { memcpy(data+10*i,&v.m,8); memcpy(data+10*i+8,&v.e,2); }
        }
        memcpy(p,words,len);
        if (regs) { c->fcw = 0x37f; c->fsw = c->top = c->ftag = 0; }
        else c->fcw |= 63;
    } else {
        memcpy(words,p,len);
        c->fcw = words[0]; c->fsw = words[step]; c->top = (c->fsw>>11)&7; c->ftag = 0;
        for (int i = 0; i < 8; i++) {
            if (((words[2*step]>>(2*i))&3) != 3) c->ftag |= 1<<i;
            if (regs) {
                u64 m; u16 e;
                memcpy(&m,data+10*i,8); memcpy(&e,data+10*i+8,2);
                *st(c,i) = ext_make(m,e);
            }
        }
    }
}
