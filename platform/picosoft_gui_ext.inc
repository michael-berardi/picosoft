/* ==== Extended GUI: GDI, Resources, Menus, Dialogs, Common Controls, UXTheme, IMM32 ==== */

/* ---- 1. Extended GDI: Charset, Text Metrics, Clipping, Regions, Palettes, Printing ---- */
API(TranslateCharsetInfo) {
    static const struct { u32 cs, cp, fs0; } tbl[] = {
        {0, 1252, 0x00000001u},   /* ANSI_CHARSET */
        {1, 1252, 0x00000001u},   /* DEFAULT_CHARSET */
        {2, 42,   0x80000000u},   /* SYMBOL_CHARSET */
        {128, 932, 0x00020000u},  /* SHIFTJIS_CHARSET */
        {129, 949, 0x00080000u},  /* HANGEUL_CHARSET */
        {134, 936, 0x00040000u},  /* GB2312_CHARSET */
        {136, 950, 0x00100000u},  /* CHINESEBIG5_CHARSET */
        {161, 1253, 0x00000008u}, /* GREEK_CHARSET */
        {162, 1254, 0x00000010u}, /* TURKISH_CHARSET */
        {163, 1258, 0x00000100u}, /* VIETNAMESE_CHARSET */
        {177, 1255, 0x00000020u}, /* HEBREW_CHARSET */
        {178, 1256, 0x00000040u}, /* ARABIC_CHARSET */
        {186, 1257, 0x00000080u}, /* BALTIC_CHARSET */
        {204, 1251, 0x00000004u}, /* RUSSIAN_CHARSET */
        {222, 874, 0x00010000u},  /* THAI_CHARSET */
        {238, 1250, 0x00000002u}, /* EASTEUROPE_CHARSET */
        {255, 437, 0x00000001u},  /* OEM_CHARSET */
    };
    u64 src = A(0); u32 *ci = P(u32, 1); u32 fl = U(2);
    if (!ci) return fail(c, E_PARAM);
    memset(ci, 0, 32);
    for (size_t i = 0; i < sizeof tbl / sizeof *tbl; i++) {
        bool hit = false;
        if (fl == 1 && (u32)src == tbl[i].cs) hit = true;          /* TCI_SRCCHARSET */
        else if (fl == 2 && (u32)src == tbl[i].cp) hit = true;     /* TCI_SRCCODEPAGE */
        else if (fl == 3 && src && (*(u32 *)src & tbl[i].fs0)) hit = true; /* TCI_SRCFONTSIG */
        if (hit) {
            ci[0] = tbl[i].cs; ci[1] = tbl[i].cp; ci[6] = tbl[i].fs0;
            return 1;
        }
    }
    if (fl == 2 && (u32)src == 65001) { ci[0] = 1; ci[1] = 65001; ci[6] = 1; return 1; }
    return fail(c, E_PARAM);
}

API(ExtCreatePen) {
    u32 style = U(0), width = U(1);
    const u32 *lb = P(u32, 2);
    Gdi *g = gnew(G_PEN);
    g->style = (int)(style & 0x0fu);
    g->null = (g->style == 5); /* PS_NULL */
    g->width = (style & 0x10000u) ? (width ? (int)width : 1) : 1;
    g->color = lb ? lb[1] : 0;
    return gdi_add(g);
}

static void measure_ex(Gdi *dc, const u16 *s, int n, int max_ext, i32 *fit_out, i32 *dx_out, i32 *sz_out) {
    int tw = 0, th = 16, ta = 12;
    if (!dc || !dc->fnt) {
        if (fit_out) *fit_out = n;
        if (sz_out) { sz_out[0] = n * 8; sz_out[1] = 16; }
        for (int i = 0; dx_out && i < n; i++) dx_out[i] = (i + 1) * 8;
        return;
    }
    ps_text_size(&dc->fnt->font, s, n, &tw, &th, &ta);
    int fit = n;
    if (dx_out || fit_out) {
        int prev = 0;
        fit = 0;
        for (int i = 0; i < n; i++) {
            int cw = 0, ch = 0, ca = 0;
            ps_text_size(&dc->fnt->font, s, i + 1, &cw, &ch, &ca);
            if (cw < prev) cw = prev;
            prev = cw;
            if (dx_out) dx_out[i] = cw;
            if (fit_out && cw <= max_ext) fit = i + 1;
        }
    }
    if (fit_out) *fit_out = fit;
    if (sz_out) { sz_out[0] = tw; sz_out[1] = th; }
}

AW(GetTextExtentExPoint) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0;
    i64 n = I(2);
    const u16 *s = n > 0 ? text_in(c, W, A(1), &n) : (const u16 *)u"";
    measure_ex(dc, s, (int)n, I(3), P(i32, 4), P(i32, 5), P(i32, 6));
    return 1;
}

API(GetTextExtentPointA) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0;
    i64 n = I(2);
    const u16 *s = n > 0 ? text_in(c, false, A(1), &n) : (const u16 *)u"";
    i32 *sz = P(i32, 3);
    int w = 0, h = 16, a = 12;
    ps_text_size(&dc->fnt->font, s, (int)n, &w, &h, &a);
    if (sz) { sz[0] = w; sz[1] = h; }
    return 1;
}

static u64 char_widths_common(Cpu *c, bool W) {
    Gdi *dc = gdi(A(0), G_DC);
    u32 first = U(1), last = U(2);
    i32 *buf = P(i32, 3);
    if (!dc || !buf || last < first) return 0;
    (void)W;
    for (u32 ch = first; ch <= last; ch++) {
        u16 u = (u16)ch;
        int w = 0, h = 0, a = 0;
        ps_text_size(&dc->fnt->font, &u, 1, &w, &h, &a);
        buf[ch - first] = w > 0 ? w : 7;
    }
    return 1;
}
API(GetCharWidth32W) { return char_widths_common(c, true); }
API(GetCharWidth32A) { return char_widths_common(c, false); }
ALIAS(GetCharWidthW, GetCharWidth32W)
ALIAS(GetCharWidthA, GetCharWidth32A)

API(GetCharABCWidthsFloatA) {
    Gdi *dc = gdi(A(0), G_DC);
    u32 first = U(1), last = U(2);
    float *abc = P(float, 3);
    if (!dc || !abc || last < first) return 0;
    for (u32 ch = first; ch <= last; ch++) {
        u16 u = (u16)ch; int w = 0, h = 0, a = 0;
        ps_text_size(&dc->fnt->font, &u, 1, &w, &h, &a);
        size_t idx = (ch - first) * 3;
        abc[idx] = 0.0f;
        abc[idx + 1] = (float)(w > 0 ? w : 7);
        abc[idx + 2] = 0.0f;
    }
    return 1;
}

API(GetOutlineTextMetricsA) {
    Gdi *dc = gdi(A(0), G_DC);
    u32 cb = U(1);
    u8 *out = P(u8, 2);
    if (!dc) return 0;
    u32 need_sz = 232;
    if (!out || !cb) return need_sz;
    u32 cp = cb < need_sz ? cb : need_sz;
    memset(out, 0, cp);
    if (cp >= 4) memcpy(out, &need_sz, 4);
    int w = 0, h = 16, a = 12;
    u16 sample = 'M';
    ps_text_size(&dc->fnt->font, &sample, 1, &w, &h, &a);
    if (cp >= 60) {
        i32 *tm = (i32 *)(out + 4);
        tm[0] = h; tm[1] = a; tm[2] = h - a; tm[3] = 0; tm[4] = 0;
        tm[5] = w > 0 ? w : 8; tm[6] = (w > 0 ? w : 8) * 2;
        tm[7] = dc->fnt->font.weight;
    }
    return cp;
}

API(GetCharacterPlacementW) {
    Gdi *dc = gdi(A(0), G_DC);
    const u16 *s = P(u16, 1); i32 n = I(2);
    u8 *res = P(u8, 4);
    if (!dc || !s || n < 0) return 0;
    int tw = 0, th = 16, ta = 12;
    ps_text_size(&dc->fnt->font, s, n, &tw, &th, &ta);
    if (res) {
        /* GCP_RESULTSW x64: 0:lStructSize, 8:lpOutString, 16:lpOrder, 24:lpDx, 32:lpCaretPos, 40:lpClass, 48:lpGlyphs, 56:nGlyphs, 60:nMaxFit */
        u64 pout = 0, pdx = 0, pgl = 0;
        memcpy(&pout, res + 8, 8); memcpy(&pdx, res + 24, 8); memcpy(&pgl, res + 48, 8);
        u32 ng = 0; memcpy(&ng, res + 56, 4);
        int cnt = (ng && (int)ng < n) ? (int)ng : n;
        int prev = 0;
        for (int i = 0; i < cnt; i++) {
            int cw = 0, ch = 0, ca = 0;
            ps_text_size(&dc->fnt->font, s, i + 1, &cw, &ch, &ca);
            if (pout) ((u16 *)pout)[i] = s[i];
            if (pgl) ((u16 *)pgl)[i] = s[i];
            if (pdx) ((i32 *)pdx)[i] = cw - prev > 0 ? cw - prev : 1;
            prev = cw;
        }
        u32 ucnt = (u32)cnt;
        memcpy(res + 56, &ucnt, 4);
        memcpy(res + 60, &ucnt, 4);
    }
    return ((u32)(u16)tw) | ((u32)(u16)th << 16);
}

API(GetCurrentObject) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0;
    switch (U(1)) {
    case 1: return gdi_handle(dc->pen);    /* OBJ_PEN */
    case 2: return gdi_handle(dc->brush);  /* OBJ_BRUSH */
    case 6: return gdi_handle(dc->fnt);    /* OBJ_FONT */
    case 7: return gdi_handle(dc->sbm);    /* OBJ_BITMAP */
    default: return 0;
    }
}

API(ExcludeClipRect) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0;
    int l = I(1), t = I(2), r = I(3), b = I(4);
    if (dc->clip.r <= dc->clip.l && dc->wnd) {
        int cw, ch; client(dc->wnd, &cw, &ch);
        dc->clip = (PsClip){0, 0, cw, ch};
    }
    PsClip *o = &dc->clip;
    if (r <= o->l || l >= o->r || b <= o->t || t >= o->b) return 2;
    if (l <= o->l && r >= o->r) {
        if (t <= o->t && b >= o->b) { o->l = o->r = o->t = o->b = 0; return 1; } /* NULLREGION */
        if (t <= o->t) o->t = b;
        else if (b >= o->b) o->b = t;
    } else if (t <= o->t && b >= o->b) {
        if (l <= o->l) o->l = r;
        else if (r >= o->r) o->r = l;
    }
    return (o->r > o->l && o->b > o->t) ? 2 : 1;
}

API(CombineRgn) {
    Gdi *dst = gdi(A(0), G_RGN), *s1 = gdi(A(1), G_RGN), *s2 = gdi(A(2), G_RGN);
    u32 mode = U(3);
    if (!dst || !s1) return 0;
    if (mode == 5) { dst->l = s1->l; dst->t = s1->t; dst->r = s1->r; dst->b = s1->b; }
    else if (!s2) return 0;
    else if (mode == 1) { /* RGN_AND */
        dst->l = s1->l > s2->l ? s1->l : s2->l;
        dst->t = s1->t > s2->t ? s1->t : s2->t;
        dst->r = s1->r < s2->r ? s1->r : s2->r;
        dst->b = s1->b < s2->b ? s1->b : s2->b;
        if (dst->r <= dst->l || dst->b <= dst->t) dst->l = dst->t = dst->r = dst->b = 0;
    } else if (mode == 2 || mode == 3) { /* RGN_OR / RGN_XOR (bounding box) */
        if (s1->r <= s1->l) { dst->l = s2->l; dst->t = s2->t; dst->r = s2->r; dst->b = s2->b; }
        else if (s2->r <= s2->l) { dst->l = s1->l; dst->t = s1->t; dst->r = s1->r; dst->b = s1->b; }
        else {
            dst->l = s1->l < s2->l ? s1->l : s2->l;
            dst->t = s1->t < s2->t ? s1->t : s2->t;
            dst->r = s1->r > s2->r ? s1->r : s2->r;
            dst->b = s1->b > s2->b ? s1->b : s2->b;
        }
    } else if (mode == 4) { /* RGN_DIFF */
        dst->l = s1->l; dst->t = s1->t; dst->r = s1->r; dst->b = s1->b;
        if (s2->l <= dst->l && s2->r >= dst->r) {
            if (s2->t <= dst->t && s2->b >= dst->b) dst->l = dst->t = dst->r = dst->b = 0;
            else if (s2->t <= dst->t && s2->b > dst->t) dst->t = s2->b;
            else if (s2->b >= dst->b && s2->t < dst->b) dst->b = s2->t;
        } else if (s2->t <= dst->t && s2->b >= dst->b) {
            if (s2->l <= dst->l && s2->r > dst->l) dst->l = s2->r;
            else if (s2->r >= dst->r && s2->l < dst->r) dst->r = s2->l;
        }
    }
    return (dst->r > dst->l && dst->b > dst->t) ? 2 : 1;
}

API(GetClipRgn) {
    Gdi *dc = gdi(A(0), G_DC), *r = gdi(A(1), G_RGN);
    if (!dc || !r) return (u64)-1;
    if (dc->clip.r <= dc->clip.l) return 0;
    r->l = dc->clip.l; r->t = dc->clip.t; r->r = dc->clip.r; r->b = dc->clip.b;
    return 1;
}

API(RectVisible) {
    Gdi *dc = gdi(A(0), G_DC); const i32 *r = P(i32, 1);
    if (!dc || !r) return 0;
    Dst d;
    if (!dst_open(dc, &d)) return 0;
    int l = r[0] + d.ox, t = r[1] + d.oy, rr = r[2] + d.ox, b = r[3] + d.oy;
    dst_close(&d);
    return rr > d.clip.l && l < d.clip.r && b > d.clip.t && t < d.clip.b;
}

API(DPtoLP) {
    Gdi *dc = gdi(A(0), G_DC); i32 *pts = P(i32, 1); int n = I(2);
    if (!dc || !pts || n < 0) return 0;
    for (int i = 0; i < n; i++) { pts[i * 2] -= dc->ox; pts[i * 2 + 1] -= dc->oy; }
    return 1;
}

API(LPtoDP) {
    Gdi *dc = gdi(A(0), G_DC); i32 *pts = P(i32, 1); int n = I(2);
    if (!dc || !pts || n < 0) return 0;
    for (int i = 0; i < n; i++) { pts[i * 2] += dc->ox; pts[i * 2 + 1] += dc->oy; }
    return 1;
}

API(SetWindowOrgEx) {
    Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0;
    i32 *p = P(i32, 3); if (p) { p[0] = -dc->ox; p[1] = -dc->oy; }
    dc->ox = -I(1); dc->oy = -I(2);
    return 1;
}
API(OffsetWindowOrgEx) {
    Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0;
    i32 *p = P(i32, 3); if (p) { p[0] = -dc->ox; p[1] = -dc->oy; }
    dc->ox -= I(1); dc->oy -= I(2);
    return 1;
}

API(GetROP2) { Gdi *dc = gdi(A(0), G_DC); return dc ? (u64)(dc->style ? dc->style : 13) : 0; }
API(SetROP2) { Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0; int old = dc->style ? dc->style : 13; dc->style = I(1); return (u64)old; }

API(SetDCBrushColor) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0xFFFFFFFFu;
    Gdi *br = gdi(stock(18), G_BRUSH);
    u32 old = br ? br->color : 0xFFFFFF;
    if (br) br->color = U(1);
    return old;
}
API(SetDCPenColor) {
    Gdi *dc = gdi(A(0), G_DC);
    if (!dc) return 0xFFFFFFFFu;
    Gdi *pn = gdi(stock(19), G_PEN);
    u32 old = pn ? pn->color : 0;
    if (pn) pn->color = U(1);
    return old;
}

API(SetDIBits) {
    Gdi *bm = gdi(A(1), G_BITMAP);
    u32 start = U(2), lines = U(3);
    const u8 *bits = P(u8, 4);
    const i32 *bi = P(i32, 5);
    if (!bm || !bits || !bi) return 0;
    int w = bi[1], h = bi[2] < 0 ? -bi[2] : bi[2];
    bool top_down = bi[2] < 0;
    u16 bpp = *(const u16 *)(const void *)(bi + 3);
    if (w <= 0 || h <= 0) return 0;
    u32 pitch = ((u32)w * bpp + 31u) / 32u * 4u;
    const u32 *pal = (const u32 *)((const u8 *)bi + (u32)bi[0]);
    u32 copied = 0;
    for (u32 i = 0; i < lines && (int)(start + i) < h; i++) {
        int dy = top_down ? (int)(start + i) : (h - 1 - (int)(start + i));
        if (dy < 0 || dy >= bm->bm.h) continue;
        const u8 *src = bits + (size_t)i * pitch;
        u32 *dst = bm->bm.px + (size_t)dy * (size_t)bm->bm.stride;
        int cw = w < bm->bm.w ? w : bm->bm.w;
        for (int x = 0; x < cw; x++) {
            u32 px = 0xFF000000u;
            if (bpp == 32) { memcpy(&px, src + x * 4, 4); }
            else if (bpp == 24) { px = 0xFF000000u | (u32)src[x * 3 + 2] << 16 | (u32)src[x * 3 + 1] << 8 | src[x * 3]; }
            else if (bpp == 8) { px = 0xFF000000u | pal[src[x]]; }
            else if (bpp == 4) { u8 v = (x & 1) ? (src[x / 2] & 15) : (src[x / 2] >> 4); px = 0xFF000000u | pal[v]; }
            else if (bpp == 1) { u8 v = (src[x / 8] >> (7 - (x & 7))) & 1; px = 0xFF000000u | pal[v]; }
            dst[x] = px;
        }
        copied++;
    }
    bm_out(bm);
    return copied;
}

/* Palettes */
API(CreatePalette) { Gdi *g = gnew(G_PALETTE); return gdi_add(g); }
API(SetPaletteEntries) { return gdi(A(0), G_PALETTE) ? U(2) : 0; }
API(SelectPalette) { return gdi(A(0), G_DC) ? A(1) : 0; }
API(RealizePalette) { return 0; }
API(UnrealizeObject) { return 1; }
API(UpdateColors) { return 1; }

/* Printing */
API(StartDocW) { Gdi *dc = gdi(A(0), G_DC); return dc ? 1 : (u64)-1; }
ALIAS(StartDocA, StartDocW)
API(StartPage) { return gdi(A(0), G_DC) ? 1 : (u64)-1; }
API(EndPage) { return gdi(A(0), G_DC) ? 1 : (u64)-1; }
API(EndDoc) { return gdi(A(0), G_DC) ? 1 : (u64)-1; }

/* ---- 2. Real PE Bitmap / Icon / Accelerator / Menu / Dialog Resource Loaders ---- */
static u64 dib_to_bitmap(const u8 *dib, size_t len, bool is_icon) {
    if (!dib || len < 40) return 0;
    u32 hdr_sz = 0; i32 w = 0, h = 0; u16 bpp = 0; u32 comp = 0, used = 0;
    memcpy(&hdr_sz, dib, 4);
    memcpy(&w, dib + 4, 4);
    memcpy(&h, dib + 8, 4);
    memcpy(&bpp, dib + 14, 2);
    memcpy(&comp, dib + 16, 4);
    memcpy(&used, dib + 32, 4);
    if (hdr_sz < 40 || w <= 0 || w > 4096) return 0;
    bool top_down = h < 0;
    int ah = h < 0 ? -h : h;
    if (is_icon) ah /= 2; /* ICON DIB stores XOR + AND mask stacked vertically */
    if (ah <= 0 || ah > 4096) return 0;
    u32 pal_n = (bpp <= 8) ? (used ? used : (1u << bpp)) : (comp == 3 ? 3u : 0u);
    size_t bits_off = (size_t)hdr_sz + (size_t)pal_n * 4;
    if (bits_off >= len) return 0;
    u32 pitch = ((u32)w * bpp + 31u) / 32u * 4u;
    const u8 *bits = dib + bits_off;
    const u32 *pal = (const u32 *)(dib + hdr_sz);
    size_t and_off = bits_off + (size_t)pitch * (size_t)ah;
    u32 and_pitch = ((u32)w + 31u) / 32u * 4u;
    bool has_and = is_icon && (and_off + (size_t)and_pitch * (size_t)ah <= len);

    Gdi *g = gnew(is_icon ? G_ICON : G_BITMAP);
    g->bm.w = w; g->bm.h = ah; g->bm.stride = w;
    g->bpp = 32; g->pitch = w * 4;
    g->bm.px = need(calloc((size_t)w * (size_t)ah, 4));
    g->bits = (u8 *)g->bm.px;
    for (int y = 0; y < ah; y++) {
        int sy = top_down ? y : (ah - 1 - y);
        if (bits_off + (size_t)(sy + 1) * pitch > len) continue;
        const u8 *row = bits + (size_t)sy * pitch;
        const u8 *arow = has_and ? (dib + and_off + (size_t)sy * and_pitch) : NULL;
        for (int x = 0; x < w; x++) {
            u32 px = 0xFF000000u;
            if (bpp == 32) { memcpy(&px, row + x * 4, 4); if (!is_icon && (px >> 24) == 0) px |= 0xFF000000u; }
            else if (bpp == 24) { px = 0xFF000000u | (u32)row[x * 3 + 2] << 16 | (u32)row[x * 3 + 1] << 8 | row[x * 3]; }
            else if (bpp == 8) { u32 c0 = row[x] < pal_n ? pal[row[x]] : 0; px = 0xFF000000u | (c0 & 0xFFFFFFu); }
            else if (bpp == 4) { u8 v = (x & 1) ? (row[x / 2] & 15) : (row[x / 2] >> 4); u32 c0 = v < pal_n ? pal[v] : 0; px = 0xFF000000u | (c0 & 0xFFFFFFu); }
            else if (bpp == 1) { u8 v = (row[x / 8] >> (7 - (x & 7))) & 1; u32 c0 = v < pal_n ? pal[v] : (v ? 0xFFFFFFu : 0); px = 0xFF000000u | (c0 & 0xFFFFFFu); }
            if (arow && bpp < 32) {
                if ((arow[x / 8] >> (7 - (x & 7))) & 1) px = 0x00000000u;
            }
            g->bm.px[(size_t)y * (size_t)w + (size_t)x] = px;
        }
    }
    return gdi_add(g);
}

static u64 load_icon_res(Module *m, u64 name, bool wide, int want_w, int want_h) {
    if (!m) return icon_new();
    u64 r = res_find(m, 14, name, wide, 0); /* RT_GROUP_ICON */
    if (r) {
        const u8 *d = m->base + ((u32 *)r)[0];
        u32 sz = ((u32 *)r)[1];
        if (sz >= 6) {
            u16 cnt = 0; memcpy(&cnt, d + 4, 2);
            u16 best_id = 0; int best_score = 1 << 30;
            int tw = want_w > 0 ? want_w : 16, th = want_h > 0 ? want_h : 16;
            for (u16 i = 0; i < cnt && (size_t)(6 + (i + 1) * 14) <= sz; i++) {
                const u8 *e = d + 6 + i * 14;
                int ew = e[0] ? e[0] : 256, eh = e[1] ? e[1] : 256;
                u16 id = 0; memcpy(&id, e + 12, 2);
                int sc = abs(ew - tw) + abs(eh - th);
                if (sc < best_score) { best_score = sc; best_id = id; }
            }
            if (best_id) {
                u64 ir = res_find(m, 3, best_id, true, 0); /* RT_ICON */
                if (ir) {
                    const u8 *id_p = m->base + ((u32 *)ir)[0];
                    u32 id_sz = ((u32 *)ir)[1];
                    u64 h = dib_to_bitmap(id_p, id_sz, true);
                    if (h) return h;
                }
            }
        }
    }
    return icon_new();
}

static u64 load_bitmap_res(Module *m, u64 name, bool wide) {
    if (!m) return 0;
    u64 r = res_find(m, 2, name, wide, 0); /* RT_BITMAP */
    if (!r) return 0;
    return dib_to_bitmap(m->base + ((u32 *)r)[0], ((u32 *)r)[1], false);
}

static u64 load_image_impl(Cpu *c, bool W) {
    Module *m = A(0) ? mod_of(A(0)) : ps_exe;
    u64 name = A(1); u32 type = U(2); int cx = I(3), cy = I(4);
    if (type == 0) { /* IMAGE_BITMAP */
        u64 h = load_bitmap_res(m, name, W);
        return h ? h : fail(c, 1814);
    }
    if (type == 1) return load_icon_res(m, name, W, cx, cy); /* IMAGE_ICON */
    return icon_new(); /* IMAGE_CURSOR */
}

static u64 load_bitmap_impl(Cpu *c, bool W) {
    u64 h = load_bitmap_res(A(0) ? mod_of(A(0)) : ps_exe, A(1), W);
    return h ? h : fail(c, 1814);
}

static u64 draw_icon_impl(Cpu *c, Gdi *dc, int x, int y, Gdi *ico, int w, int h) {
    (void)c;
    if (!dc || !ico || !ico->bm.px || !ico->bm.w || !ico->bm.h) return 1;
    Dst d;
    if (!dst_open(dc, &d)) return 1;
    if (w <= 0) w = ico->bm.w;
    if (h <= 0) h = ico->bm.h;
    for (int dy = 0; dy < h; dy++) {
        int sy = dy * ico->bm.h / h;
        for (int dx = 0; dx < w; dx++) {
            int sx = dx * ico->bm.w / w;
            u32 sp = ico->bm.px[(size_t)sy * (size_t)ico->bm.stride + (size_t)sx];
            u32 sa = sp >> 24;
            if (!sa) continue;
            int tx = x + dx + d.ox, ty = y + dy + d.oy;
            if (tx < d.clip.l || tx >= d.clip.r || ty < d.clip.t || ty >= d.clip.b) continue;
            if (sa == 255) { d.bm->px[(size_t)ty * (size_t)d.bm->stride + (size_t)tx] = sp; }
            else {
                u32 dp = d.bm->px[(size_t)ty * (size_t)d.bm->stride + (size_t)tx];
                u32 ia = 255 - sa;
                u32 r = (((sp >> 16) & 255) * sa + ((dp >> 16) & 255) * ia) / 255;
                u32 g = (((sp >> 8) & 255) * sa + ((dp >> 8) & 255) * ia) / 255;
                u32 b = ((sp & 255) * sa + (dp & 255) * ia) / 255;
                d.bm->px[(size_t)ty * (size_t)d.bm->stride + (size_t)tx] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
    }
    dst_close(&d);
    return 1;
}

API(GetIconInfo) {
    Gdi *ico = gdi(A(0), G_ICON);
    u8 *ii = P(u8, 1);
    if (!ico || !ii) return fail(c, E_PARAM);
    memset(ii, 0, ps_bias ? 20 : 32);
    u32 fIcon = 1; memcpy(ii, &fIcon, 4);
    int w = ico->bm.w ? ico->bm.w : 16, h = ico->bm.h ? ico->bm.h : 16;
    Gdi *c_bm = gnew(G_BITMAP);
    c_bm->bm.w = w; c_bm->bm.h = h; c_bm->bm.stride = w; c_bm->bpp = 32; c_bm->pitch = w * 4;
    c_bm->bm.px = need(calloc((size_t)w * (size_t)h, 4));
    if (ico->bm.px) memcpy(c_bm->bm.px, ico->bm.px, (size_t)w * (size_t)h * 4);
    Gdi *m_bm = gnew(G_BITMAP);
    m_bm->bm.w = w; m_bm->bm.h = h; m_bm->bm.stride = w; m_bm->bpp = 32; m_bm->pitch = w * 4;
    m_bm->bm.px = need(calloc((size_t)w * (size_t)h, 4));
    u64 hm = gdi_add(m_bm), hc = gdi_add(c_bm);
    memcpy(ii + (ps_bias ? 12 : 16), &hm, ps_bias ? 4 : 8);
    memcpy(ii + (ps_bias ? 16 : 24), &hc, ps_bias ? 4 : 8);
    return 1;
}

API(CopyImage) {
    Gdi *src = gdi(A(0), 0);
    if (!src) return 0;
    Gdi *dst = gnew(src->type);
    *dst = *src;
    dst->stock = false; dst->bits = NULL;
    if (src->bm.px && src->bm.w > 0 && src->bm.h > 0) {
        int dw = I(2) > 0 ? I(2) : src->bm.w, dh = I(3) > 0 ? I(3) : src->bm.h;
        dst->bm.w = dw; dst->bm.h = dh; dst->bm.stride = dw;
        dst->bm.px = need(malloc((size_t)dw * (size_t)dh * 4));
        dst->bits = (u8 *)dst->bm.px;
        for (int y = 0; y < dh; y++) {
            int sy = y * src->bm.h / dh;
            for (int x = 0; x < dw; x++) {
                int sx = x * src->bm.w / dw;
                dst->bm.px[(size_t)y * (size_t)dw + (size_t)x] = src->bm.px[(size_t)sy * (size_t)src->bm.stride + (size_t)sx];
            }
        }
    }
    return gdi_add(dst);
}

API(CreateMappedBitmap) {
    u64 h = load_bitmap_res(A(0) ? mod_of(A(0)) : ps_exe, A(1), true);
    return h;
}
API(LoadIconMetric) {
    u64 h = load_icon_res(A(0) ? mod_of(A(0)) : ps_exe, A(1), true, U(2) ? 32 : 16, U(2) ? 32 : 16);
    if (!A(3)) return 0x80070057u;
    *P(u64, 3) = h;
    return 0;
}
API(LoadIconWithScaleDown) {
    u64 h = load_icon_res(A(0) ? mod_of(A(0)) : ps_exe, A(1), true, I(2), I(3));
    if (!A(4)) return 0x80070057u;
    *P(u64, 4) = h;
    return 0;
}

/* Real RT_ACCELERATOR resource loader */
static u64 load_accel_impl(Cpu *c, bool W) {
    Module *m = A(0) ? mod_of(A(0)) : ps_exe;
    u64 r = res_find(m, 9, A(1), W, 0); /* RT_ACCELERATOR */
    if (!r) return fail(c, 1813);
    const u8 *d = m->base + ((u32 *)r)[0];
    u32 sz = ((u32 *)r)[1];
    u32 cnt = sz / 8;
    if (!cnt) return 0;
    Accel *t = need(calloc(cnt + 1, sizeof *t));
    u32 n = 0;
    for (u32 i = 0; i < cnt; i++) {
        u16 fl = 0, key = 0, cmd = 0;
        memcpy(&fl, d + i * 8, 2);
        memcpy(&key, d + i * 8 + 2, 2);
        memcpy(&cmd, d + i * 8 + 4, 2);
        t[n].virt = (u8)(fl & 0x7f);
        t[n].key = key;
        t[n].cmd = cmd;
        n++;
        if (fl & 0x80) break;
    }
    /* Return handle matching CreateAcceleratorTableW layout: [count: u32, pad: u32, Accel[count]] */
    /* Wait: let's check how g_accels works in picosoft_win32.c! We call api_CreateAcceleratorTableW directly! */
    u64 saved0 = c->r[RCX], saved1 = c->r[RDX];
    c->r[RCX] = (u64)t; c->r[RDX] = n;
    u64 h = api_CreateAcceleratorTableW(c);
    c->r[RCX] = saved0; c->r[RDX] = saved1;
    free(t);
    return h;
}

/* ---- 3. Real Menus (RT_MENU parser + full manipulation + Menu Bar rendering) ---- */
static u64 menu_new_slot(void) {
    for (u32 i = 0; i < 256; i++) if (!g_menus[i]) { g_menus[i] = need(calloc(1, sizeof(Menu))); return 0x02000000u + i; }
    return 0;
}

static size_t parse_menu_std(const u8 *d, size_t pos, size_t sz, Menu *m) {
    while (pos + 4 <= sz) {
        u16 fl = 0; memcpy(&fl, d + pos, 2); pos += 2;
        u16 id = 0;
        bool pop = (fl & 0x10) != 0;
        if (!pop) { if (pos + 2 > sz) break; memcpy(&id, d + pos, 2); pos += 2; }
        /* UTF-16 NUL-terminated label */
        const u16 *ws = (const u16 *)(d + pos);
        size_t wl = 0;
        while (pos + (wl + 1) * 2 <= sz && ws[wl]) wl++;
        pos += (wl + 1) * 2;
        char utf8[256] = "";
        if (wl) { u32 n = ps_utf16_to_8(ws, (i64)wl, utf8, sizeof utf8 - 1); utf8[n] = 0; }
        u64 sub = 0;
        if (pop) {
            sub = menu_new_slot();
            if (sub) pos = parse_menu_std(d, pos, sz, menu(sub));
        }
        if (m && m->n < 128) {
            m->it[m->n].fl = fl & ~0x80u;
            m->it[m->n].id = pop ? sub : id;
            m->it[m->n].sub = sub;
            m->it[m->n].t = utf8[0] ? strdup(utf8) : NULL;
            if (!pop && !id && !utf8[0]) m->it[m->n].fl |= 0x800; /* MF_SEPARATOR */
            m->n++;
        }
        if (fl & 0x80) break; /* MF_END */
    }
    return pos;
}

static size_t parse_menu_ex(const u8 *d, size_t pos, size_t sz, Menu *m) {
    while (pos + 14 <= sz) {
        pos = (pos + 3) & ~(size_t)3;
        if (pos + 14 > sz) break;
        u32 type = 0, state = 0, id = 0; u16 flags = 0;
        memcpy(&type, d + pos, 4);
        memcpy(&state, d + pos + 4, 4);
        memcpy(&id, d + pos + 8, 4);
        memcpy(&flags, d + pos + 12, 2);
        pos += 14;
        const u16 *ws = (const u16 *)(d + pos);
        size_t wl = 0;
        while (pos + (wl + 1) * 2 <= sz && ws[wl]) wl++;
        pos += (wl + 1) * 2;
        char utf8[256] = "";
        if (wl) { u32 n = ps_utf16_to_8(ws, (i64)wl, utf8, sizeof utf8 - 1); utf8[n] = 0; }
        bool pop = (flags & 0x01) != 0;
        u64 sub = 0;
        if (pop) {
            pos = (pos + 3) & ~(size_t)3;
            pos += 4; /* dwHelpId */
            sub = menu_new_slot();
            if (sub) pos = parse_menu_ex(d, pos, sz, menu(sub));
        }
        if (m && m->n < 128) {
            m->it[m->n].fl = (type & 0x800u) | (state & 0x0bu) | (pop ? 0x10u : 0u);
            m->it[m->n].id = pop ? sub : id;
            m->it[m->n].sub = sub;
            m->it[m->n].t = utf8[0] ? strdup(utf8) : NULL;
            m->n++;
        }
        if (flags & 0x80) break;
    }
    return pos;
}

static u64 load_menu_res(Module *m, u64 name, bool wide) {
    if (!m || !name) return 0;
    u64 r = res_find(m, 4, name, wide, 0); /* RT_MENU */
    if (!r) return 0;
    const u8 *d = m->base + ((u32 *)r)[0];
    u32 sz = ((u32 *)r)[1];
    if (sz < 4) return 0;
    u16 ver = 0, off = 0;
    memcpy(&ver, d, 2); memcpy(&off, d + 2, 2);
    u64 mh = menu_new_slot();
    if (!mh) return 0;
    if (ver == 1 && sz >= (u32)off + 8) parse_menu_ex(d, (size_t)off + 4, sz, menu(mh));
    else parse_menu_std(d, (size_t)off + 4, sz, menu(mh));
    return mh;
}

static int menu_find_idx(Menu *m, u32 item, bool by_pos, Menu **owner_out) {
    if (!m) return -1;
    if (by_pos) {
        if ((int)item >= 0 && (int)item < m->n) { if (owner_out) *owner_out = m; return (int)item; }
        return -1;
    }
    for (int i = 0; i < m->n; i++) {
        if ((u32)m->it[i].id == item) { if (owner_out) *owner_out = m; return i; }
        if (m->it[i].sub) {
            int sub = menu_find_idx(menu(m->it[i].sub), item, false, owner_out);
            if (sub >= 0) return sub;
        }
    }
    return -1;
}

AW(InsertMenuItem) {
    Menu *m = menu(A(0)); u32 item = U(1); bool by_pos = U(2) != 0; const u8 *mi = P(u8, 3);
    if (!m || !mi || m->n >= 128) return 0;
    u32 mask = 0, type = 0, state = 0, id = 0; u64 sub = 0, txt_p = 0;
    memcpy(&mask, mi + 4, 4); memcpy(&type, mi + 8, 4); memcpy(&state, mi + 12, 4);
    memcpy(&id, mi + 16, 4); memcpy(&sub, mi + 24, 8); memcpy(&txt_p, mi + 56, 8);
    int idx = by_pos ? (int)item : menu_find_idx(m, item, false, NULL);
    if (idx < 0 || idx > m->n) idx = m->n;
    for (int i = m->n; i > idx; i--) m->it[i] = m->it[i - 1];
    memset(&m->it[idx], 0, sizeof m->it[idx]);
    m->it[idx].fl = ((mask & 0x100) ? (type & 0x800u) : 0) | ((mask & 1) ? (state & 0x0bu) : 0) | ((mask & 4) && sub ? 0x10u : 0);
    m->it[idx].id = ((mask & 4) && sub) ? sub : ((mask & 2) ? id : 0);
    m->it[idx].sub = (mask & 4) ? sub : 0;
    if ((mask & 0x40 || mask & 0x10) && txt_p && !(type & 0x800)) {
        char *s = str_in(c, W, txt_p);
        m->it[idx].t = s ? strdup(s) : NULL;
    }
    m->n++;
    return 1;
}

AW(GetMenuItemInfo) {
    Menu *m = menu(A(0)), *om = NULL; u32 item = U(1); bool by_pos = U(2) != 0; u8 *mi = P(u8, 3);
    if (!m || !mi) return 0;
    int idx = menu_find_idx(m, item, by_pos, &om);
    if (idx < 0 || !om) return 0;
    u32 mask = 0; memcpy(&mask, mi + 4, 4);
    if (mask & 1) { u32 st = om->it[idx].fl & 0x0bu; memcpy(mi + 12, &st, 4); }
    if (mask & 2) { u32 id = (u32)om->it[idx].id; memcpy(mi + 16, &id, 4); }
    if (mask & 4) { u64 sub = om->it[idx].sub; memcpy(mi + 24, &sub, 8); }
    if (mask & 0x100) { u32 tp = (om->it[idx].fl & 0x800) ? 0x800u : 0u; memcpy(mi + 8, &tp, 4); }
    if (mask & 0x50) { /* MIIM_STRING | MIIM_TYPE */
        u64 dst = 0; u32 cch = 0;
        memcpy(&dst, mi + 56, 8); memcpy(&cch, mi + 64, 4);
        const char *t = om->it[idx].t ? om->it[idx].t : "";
        u32 u = str_units(W, t) - 1;
        if (dst && cch) str_cut(W, dst, cch, t);
        memcpy(mi + 64, &u, 4);
    }
    return 1;
}

static u64 set_menu_item_info_impl(Cpu *c, bool W) {
    Menu *m = menu(A(0)), *om = NULL; u32 item = U(1); bool by_pos = U(2) != 0; const u8 *mi = P(u8, 3);
    if (!m || !mi) return 0;
    int idx = menu_find_idx(m, item, by_pos, &om);
    if (idx < 0 || !om) return 0;
    u32 mask = 0, type = 0, state = 0, id = 0; u64 sub = 0, txt_p = 0;
    memcpy(&mask, mi + 4, 4); memcpy(&type, mi + 8, 4); memcpy(&state, mi + 12, 4);
    memcpy(&id, mi + 16, 4); memcpy(&sub, mi + 24, 8); memcpy(&txt_p, mi + 56, 8);
    if (mask & 1) om->it[idx].fl = (om->it[idx].fl & ~0x0bu) | (state & 0x0bu);
    if (mask & 2) om->it[idx].id = id;
    if (mask & 4) { om->it[idx].sub = sub; if (sub) om->it[idx].fl |= 0x10; else om->it[idx].fl &= ~0x10u; }
    if (mask & 0x100) { if (type & 0x800) om->it[idx].fl |= 0x800; else om->it[idx].fl &= ~0x800u; }
    if ((mask & 0x40 || ((mask & 0x10) && !(type & 0x800))) && txt_p) {
        free(om->it[idx].t);
        char *s = str_in(c, W, txt_p);
        om->it[idx].t = s ? strdup(s) : NULL;
    }
    return 1;
}

API(GetMenuState) {
    Menu *m = menu(A(0)), *om = NULL;
    int idx = menu_find_idx(m, U(1), (U(2) & 0x400) != 0, &om);
    if (idx < 0 || !om) return (u64)-1;
    if (om->it[idx].sub) {
        Menu *sm = menu(om->it[idx].sub);
        return (om->it[idx].fl & 0xffu) | ((u32)(sm ? sm->n : 0) << 8);
    }
    return om->it[idx].fl & 0xffffu;
}
API(GetMenuItemID) {
    Menu *m = menu(A(0)); int pos = I(1);
    if (!m || pos < 0 || pos >= m->n) return (u64)-1;
    return m->it[pos].sub ? (u64)-1 : (u32)m->it[pos].id;
}
AW(GetMenuString) {
    Menu *m = menu(A(0)), *om = NULL;
    int idx = menu_find_idx(m, U(1), (U(4) & 0x400) != 0, &om);
    if (idx < 0 || !om || !om->it[idx].t) return 0;
    u32 cap = U(3);
    if (!A(2) || !cap) return str_units(W, om->it[idx].t) - 1;
    str_cut(W, A(2), cap, om->it[idx].t);
    u32 n = str_units(W, om->it[idx].t) - 1;
    return n < cap - 1 ? n : cap - 1;
}
API(RemoveMenu) {
    Menu *m = menu(A(0)), *om = NULL;
    int idx = menu_find_idx(m, U(1), (U(2) & 0x400) != 0, &om);
    if (idx < 0 || !om) return 0;
    free(om->it[idx].t);
    for (int i = idx; i + 1 < om->n; i++) om->it[i] = om->it[i + 1];
    om->n--;
    return 1;
}
API(SetMenuDefaultItem) { (void)c; return menu(A(0)) != NULL; }
API(SetMenuItemBitmaps) { (void)c; return menu(A(0)) != NULL; }
API(GetMenuBarInfo) {
    Wnd *w = wnd(A(0)); u8 *mbi = P(u8, 3);
    if (!w || !mbi || !w->menu) return 0;
    u32 sz = 0; memcpy(&sz, mbi, 4);
    u32 size = ps_bias ? 32 : 48;
    if (sz < size) return 0;
    memset(mbi + 4, 0, size - 4);
    i32 r[4] = {w->x + 8, w->y + 31, w->x + w->w - 8, w->y + 51};
    memcpy(mbi + 4, r, 16);
    memcpy(mbi + (ps_bias ? 20 : 24), &w->menu, ps_bias ? 4 : 8);
    return 1;
}
API(InsertMenuA) {
    Menu *m = menu(A(0)); if (!m || m->n >= 128) return 0;
    u32 fl = U(2); bool by_pos = (fl & 0x400) != 0;
    int idx = by_pos ? I(1) : menu_find_idx(m, U(1), false, NULL);
    if (idx < 0 || idx > m->n) idx = m->n;
    for (int i = m->n; i > idx; i--) m->it[i] = m->it[i - 1];
    char *t = (fl & 0x904) ? NULL : str_in(c, false, A(4));
    m->it[idx].fl = fl & ~0x400u; m->it[idx].id = A(3); m->it[idx].sub = (fl & 0x10) ? A(3) : 0; m->it[idx].t = t ? strdup(t) : NULL;
    m->n++;
    return 1;
}

/* Render top-level window's menu bar cleanly above client pixels in snapshot(). */
static void dump_gui_tree(Wnd *w);
static void snapshot_with_menubar(Wnd *w) {
    Menu *m = (!w->parent && w->menu) ? menu(w->menu) : NULL;
    int mh = (m && m->n > 0) ? 22 : 0;
    int sw = w->bm.w, sh = w->bm.h + mh;
    free(g_shot);
    g_shot = need(malloc((size_t)sw * (size_t)sh * 4));
    if (mh) {
        /* Paint crisp Windows-style menu bar */
        PsBitmap mbm = {g_shot, sw, sh, sw};
        for (int y = 0; y < mh - 1; y++)
            for (int x = 0; x < sw; x++) g_shot[(size_t)y * (size_t)sw + (size_t)x] = 0xFFF5F5F5u;
        for (int x = 0; x < sw; x++) g_shot[(size_t)(mh - 1) * (size_t)sw + (size_t)x] = 0xFFD0D0D0u;
        PsFont f = {.height = 13, .weight = 400, .face = "Segoe UI"};
        PsClip clip = {0, 0, sw, mh - 1};
        int x = 8;
        for (int i = 0; i < m->n && x < sw - 8; i++) {
            if (!m->it[i].t || (m->it[i].fl & 0x800)) continue;
            /* Strip mnemonic '&' */
            char clean[64]; size_t ci = 0;
            for (const char *p = m->it[i].t; *p && ci + 1 < sizeof clean; p++) {
                if (*p == '&' && p[1] && p[1] != '&') continue;
                clean[ci++] = *p;
            }
            clean[ci] = 0;
            u16 *ws = wide_dup(clean);
            int tw = 0, th = 14, ta = 11;
            ps_text_size(&f, ws, (int)len16(ws), &tw, &th, &ta);
            ps_text_draw(&mbm, &f, ws, (int)len16(ws), x, (mh - th) / 2, 0xFF1A1A1Au, clip);
            free(ws);
            x += tw + 14;
        }
    }
    memcpy(g_shot + (size_t)mh * (size_t)sw, w->bm.px, (size_t)sw * (size_t)w->bm.h * 4);
    g_shot_w = sw; g_shot_h = sh;
    if (getenv("PICOSOFT_DUMP_GUI")) dump_gui_tree(w);
}

/* ---- 4. Window Properties, Subclassing, Scrollbars, Hooks, Drawing ---- */
typedef struct WProp { char *name; u32 atom; u64 val; struct WProp *next; } WProp;
typedef struct WSub { u64 fn, id, ref; struct WSub *next; } WSub;
typedef struct WScroll { i32 min, max, pos, track; u32 page; bool visible; } WScroll;

/* Auxiliary per-window extension table keyed by Wnd slot index (0..MAXW-1) */
typedef struct WndExt {
    WProp *props;
    WSub *subs;
    u64 orig_proc;
    WScroll sb[2]; /* 0=SB_HORZ, 1=SB_VERT */
    /* Dialog state */
    bool is_dlg;
    u64 dlg_proc;
    bool dlg_done;
    i64 dlg_res;
    u64 dlg_owner;
    /* Common control state */
    void *ctl;
    int ctl_kind;
} WndExt;
static WndExt g_wext[MAXW];

static WndExt *wext(const Wnd *w) {
    if (!w) return NULL;
    u32 i = ((u32)w->h - 0x10000) / 2;
    return i < MAXW ? &g_wext[i] : NULL;
}

static void wext_clear(Wnd *w) {
    WndExt *e = wext(w);
    if (!e) return;
    while (e->props) { WProp *n = e->props->next; free(e->props->name); free(e->props); e->props = n; }
    while (e->subs) { WSub *n = e->subs->next; free(e->subs); e->subs = n; }
    free(e->ctl);
    memset(e, 0, sizeof *e);
}

AW(SetProp) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    if (!e || !A(1)) return 0;
    bool is_atom = A(1) <= 65535;
    char *nm = is_atom ? NULL : str_in(c, W, A(1));
    for (WProp *p = e->props; p; p = p->next) {
        if (is_atom ? (p->atom == (u32)A(1)) : (p->name && !strcasecmp(p->name, nm))) {
            p->val = A(2); return 1;
        }
    }
    WProp *p = need(calloc(1, sizeof *p));
    p->atom = is_atom ? (u32)A(1) : 0;
    p->name = nm ? strdup(nm) : NULL;
    p->val = A(2);
    p->next = e->props; e->props = p;
    return 1;
}
AW(GetProp) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    if (!e || !A(1)) return 0;
    bool is_atom = A(1) <= 65535;
    char *nm = is_atom ? NULL : str_in(c, W, A(1));
    for (WProp *p = e->props; p; p = p->next) {
        if (is_atom ? (p->atom == (u32)A(1)) : (p->name && !strcasecmp(p->name, nm))) return p->val;
    }
    return 0;
}
AW(RemoveProp) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    if (!e || !A(1)) return 0;
    bool is_atom = A(1) <= 65535;
    char *nm = is_atom ? NULL : str_in(c, W, A(1));
    for (WProp **pp = &e->props; *pp; pp = &(*pp)->next) {
        WProp *p = *pp;
        if (is_atom ? (p->atom == (u32)A(1)) : (p->name && !strcasecmp(p->name, nm))) {
            u64 v = p->val; *pp = p->next; free(p->name); free(p); return v;
        }
    }
    return 0;
}

/* ComCtl32 Window Subclassing (#410..#413) */
typedef struct SubFrame { u64 hwnd; WSub *cur; struct SubFrame *prev; } SubFrame;
static _Thread_local SubFrame *t_subframe;

static u64 subclass_dispatch(Cpu *c) {
    u64 h = A(0), wp = A(2), lp = A(3); u32 m = U(1);
    Wnd *w = wnd(h); WndExt *e = wext(w);
    if (!e) return 0;
    WSub *s = e->subs;
    if (!s) return e->orig_proc ? call_proc(c, e->orig_proc, h, m, wp, lp) : def_proc(c, h, m, wp, lp, true);
    SubFrame sf = {h, s, t_subframe};
    t_subframe = &sf;
    u64 r = PS_CALL(c, s->fn, h, m, wp, lp, s->id, s->ref);
    t_subframe = sf.prev;
    return r;
}

API(DefSubclassProc) {
    u64 h = A(0), wp = A(2), lp = A(3); u32 m = U(1);
    Wnd *w = wnd(h); WndExt *e = wext(w);
    if (!e) return 0;
    SubFrame *sf = t_subframe;
    while (sf && sf->hwnd != h) sf = sf->prev;
    WSub *next = (sf && sf->cur) ? sf->cur->next : NULL;
    if (next) {
        SubFrame nsf = {h, next, t_subframe};
        t_subframe = &nsf;
        u64 r = PS_CALL(c, next->fn, h, m, wp, lp, next->id, next->ref);
        t_subframe = nsf.prev;
        return r;
    }
    return e->orig_proc ? call_proc(c, e->orig_proc, h, m, wp, lp) : def_proc(c, h, m, wp, lp, true);
}

API(SetWindowSubclass) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    u64 fn = A(1), id = A(2), ref = A(3);
    if (!e || !fn) return 0;
    for (WSub *s = e->subs; s; s = s->next) {
        if (s->fn == fn && s->id == id) { s->ref = ref; return 1; }
    }
    u64 disp = ps_thunk_fn(subclass_dispatch);
    if (w->proc != disp) { e->orig_proc = w->proc; w->proc = disp; }
    WSub *s = need(calloc(1, sizeof *s));
    s->fn = fn; s->id = id; s->ref = ref;
    s->next = e->subs; e->subs = s;
    return 1;
}
API(GetWindowSubclass) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    if (!e) return 0;
    for (WSub *s = e->subs; s; s = s->next) {
        if (s->fn == A(1) && s->id == A(2)) { PUT(u64, 3, s->ref); return 1; }
    }
    return 0;
}
API(RemoveWindowSubclass) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    if (!e) return 0;
    for (WSub **pp = &e->subs; *pp; pp = &(*pp)->next) {
        if ((*pp)->fn == A(1) && (*pp)->id == A(2)) {
            WSub *d = *pp; *pp = d->next; free(d);
            if (!e->subs && e->orig_proc && w->proc == ps_thunk_fn(subclass_dispatch)) w->proc = e->orig_proc;
            return 1;
        }
    }
    return 0;
}

/* Scrollbars */
static u64 set_scroll_info_impl(Cpu *c) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    int bar = I(1); const u32 *si = P(u32, 2);
    if (!e || !si) return 0;
    int bi = (bar == 1) ? 1 : 0;
    u32 mask = si[1];
    if (mask & 1) { e->sb[bi].min = (i32)si[2]; e->sb[bi].max = (i32)si[3]; }
    if (mask & 2) e->sb[bi].page = si[4];
    if (mask & 4) e->sb[bi].pos = (i32)si[5];
    if (e->sb[bi].pos < e->sb[bi].min) e->sb[bi].pos = e->sb[bi].min;
    int lim = e->sb[bi].max - (e->sb[bi].page > 0 ? (int)e->sb[bi].page - 1 : 0);
    if (lim < e->sb[bi].min) lim = e->sb[bi].min;
    if (e->sb[bi].pos > lim) e->sb[bi].pos = lim;
    e->sb[bi].track = e->sb[bi].pos;
    if (U(3)) mark(w, false);
    return (u64)(u32)e->sb[bi].pos;
}
static u64 get_scroll_info_impl(Cpu *c) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w);
    int bar = I(1); u32 *si = P(u32, 2);
    if (!e || !si) return 0;
    int bi = (bar == 1) ? 1 : 0;
    u32 mask = si[1];
    if (mask & 1) { si[2] = (u32)e->sb[bi].min; si[3] = (u32)e->sb[bi].max; }
    if (mask & 2) si[4] = e->sb[bi].page;
    if (mask & 4) si[5] = (u32)e->sb[bi].pos;
    if (mask & 16) si[6] = (u32)e->sb[bi].track;
    return 1;
}
API(SetScrollPos) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w); if (!e) return 0;
    int bi = I(1) == 1 ? 1 : 0; int old = e->sb[bi].pos;
    e->sb[bi].pos = e->sb[bi].track = I(2);
    if (U(3)) mark(w, false);
    return (u64)(u32)old;
}
API(GetScrollPos) { Wnd *w = wnd(A(0)); WndExt *e = wext(w); if (!e) return 0; return (u64)(u32)e->sb[I(1) == 1 ? 1 : 0].pos; }
API(SetScrollRange) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w); if (!e) return 0;
    int bi = I(1) == 1 ? 1 : 0; e->sb[bi].min = I(2); e->sb[bi].max = I(3);
    if (U(4)) mark(w, false);
    return 1;
}
API(GetScrollRange) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w); if (!e) return 0;
    int bi = I(1) == 1 ? 1 : 0; PUT(i32, 2, e->sb[bi].min); PUT(i32, 3, e->sb[bi].max);
    return 1;
}
API(ShowScrollBar) {
    Wnd *w = wnd(A(0)); WndExt *e = wext(w); if (!e) return 0;
    int bar = I(1); bool show_it = U(2) != 0;
    if (bar == 0 || bar == 3) e->sb[0].visible = show_it;
    if (bar == 1 || bar == 3) e->sb[1].visible = show_it;
    return 1;
}
API(GetScrollBarInfo) {
    Wnd *w = wnd(A(0)); u8 *sbi = P(u8, 2);
    if (!w || !sbi) return 0;
    u32 sz = 0; memcpy(&sz, sbi, 4);
    if (sz < 60) return 0;
    memset(sbi + 4, 0, sz - 4);
    i32 cw, ch; client(w, &cw, &ch);
    i32 r[4] = {w->x + cw - 17, w->y, w->x + cw, w->y + ch};
    if (U(1) == 0xFFFFFFFAu) { r[0] = w->x; r[1] = w->y + ch - 17; r[2] = w->x + cw; r[3] = w->y + ch; }
    memcpy(sbi + 4, r, 16);
    i32 dxy = 17; memcpy(sbi + 20, &dxy, 4);
    return 1;
}
API(ScrollWindow) { Wnd *w = wnd(A(0)); if (!w) return 0; mark(w, true); return 1; }
static u64 scroll_window_ex_impl(Cpu *c) { Wnd *w = wnd(A(0)); if (!w) return 0; mark(w, true); return 2; }

/* Drawing helpers */
static u64 draw_edge_impl(Cpu *c) {
    Gdi *dc = gdi(A(0), G_DC); i32 *r = P(i32, 1); u32 edge = U(2);
    if (!dc || !r) return 0;
    Dst d; if (!dst_open(dc, &d)) return 0;
    bool sunken = (edge & 0x0au) != 0;
    Gdi tl = {.type = G_PEN, .color = sunken ? 0x808080 : 0xFFFFFF, .width = 1};
    Gdi br = {.type = G_PEN, .color = sunken ? 0xFFFFFF : 0x808080, .width = 1};
    line(&d, r[0], r[1], r[2], r[1], &tl); line(&d, r[0], r[1], r[0], r[3], &tl);
    line(&d, r[0], r[3] - 1, r[2], r[3] - 1, &br); line(&d, r[2] - 1, r[1], r[2] - 1, r[3], &br);
    dst_close(&d);
    return 1;
}
static u64 draw_focus_rect_impl(Cpu *c) {
    Gdi *dc = gdi(A(0), G_DC); const i32 *r = P(i32, 1);
    if (!dc || !r) return 0;
    Dst d; if (!dst_open(dc, &d)) return 0;
    for (int x = r[0]; x < r[2]; x += 2) { put_px(&d, x, r[1], 0xFF606060u); put_px(&d, x, r[3] - 1, 0xFF606060u); }
    for (int y = r[1]; y < r[3]; y += 2) { put_px(&d, r[0], y, 0xFF606060u); put_px(&d, r[2] - 1, y, 0xFF606060u); }
    dst_close(&d);
    return 1;
}
static u64 draw_frame_control_impl(Cpu *c) {
    Gdi *dc = gdi(A(0), G_DC); const i32 *r = P(i32, 1);
    if (!dc || !r) return 0;
    Dst d; if (!dst_open(dc, &d)) return 0;
    fill_cr(&d, r[0], r[1], r[2], r[3], sys_color(15));
    Gdi pen = {.type = G_PEN, .color = 0x808080, .width = 1};
    outline(&d, r[0], r[1], r[2], r[3], &pen);
    dst_close(&d);
    return 1;
}
API(DrawAnimatedRects) { (void)c; return 1; }
API(GetUpdateRgn) {
    Wnd *w = wnd(A(0)); Gdi *r = gdi(A(1), G_RGN);
    if (!w || !r) return 0;
    if (!w->dirty) { r->l = r->t = r->r = r->b = 0; return 1; }
    int cw, ch; client(w, &cw, &ch);
    r->l = 0; r->t = 0; r->r = cw; r->b = ch;
    return 2;
}

/* Hooks */
typedef struct Hook { int id; u64 fn; u32 tid; bool used; } Hook;
static Hook g_hooks[64];
AW(SetWindowsHookEx) {
    for (int i = 0; i < 64; i++) if (!g_hooks[i].used) {
        g_hooks[i] = (Hook){I(0), A(1), U(3), true};
        return 0x05000000u + (u64)i;
    }
    return 0;
}
API(UnhookWindowsHookEx) { u32 i = (u32)A(0) - 0x05000000u; if (i < 64 && g_hooks[i].used) { g_hooks[i].used = false; return 1; } return 0; }
API(CallNextHookEx) { (void)c; return 0; }

/* Window queries, character helpers, input, clipboard */
AW(FindWindowEx) {
    Wnd *par = A(0) ? wnd(A(0)) : NULL;
    u64 after = A(1);
    char *cn = A(2) > 65535 ? str_in(c, W, A(2)) : NULL;
    char *tx = A(3) ? str_in(c, W, A(3)) : NULL;
    bool seen = (after == 0);
    for (int i = 0; i < MAXW; i++) {
        Wnd *w = g_wnd[i];
        if (!w || w->dead || w->parent != par) continue;
        if (!seen) { if (w->h == after) seen = true; continue; }
        if (cn && (!w->cls || strcasecmp(w->cls, cn))) continue;
        if (tx && (!w->text || strcmp(w->text, tx))) continue;
        return w->h;
    }
    return 0;
}
API(IsChild) {
    Wnd *par = wnd(A(0)), *ch = wnd(A(1));
    if (!par || !ch) return 0;
    for (Wnd *p = ch->parent; p; p = p->parent) if (p == par) return 1;
    return 0;
}
API(EnumThreadWindows) {
    u32 t = U(0); u64 fn = A(1), lp = A(2);
    for (int i = 0; i < MAXW; i++) {
        Wnd *w = g_wnd[i];
        if (w && !w->dead && !w->parent && w->owner_tid == t) {
            if (!PS_CALL(c, fn, w->h, lp)) return 0;
        }
    }
    return 1;
}
API(ChildWindowFromPointEx) {
    Wnd *par = wnd(A(0)); if (!par) return 0;
    u64 pt = A(1); i32 px = (i32)(u32)pt, py = (i32)(u32)(pt >> 32);
    u32 fl = U(2);
    for (int i = MAXW - 1; i >= 0; i--) {
        Wnd *w = g_wnd[i];
        if (!w || w->dead || w->parent != par) continue;
        if ((fl & 1) && !w->shown) continue;
        if ((fl & 2) && (w->style & 0x08000000u)) continue;
        if (px >= w->x && px < w->x + w->w && py >= w->y && py < w->y + w->hgt) return w->h;
    }
    return par->h;
}
API(WindowFromPoint) {
    u64 pt = A(0); i32 px = (i32)(u32)pt, py = (i32)(u32)(pt >> 32);
    for (int i = MAXW - 1; i >= 0; i--) {
        Wnd *w = g_wnd[i];
        if (!w || w->dead || !visible(w)) continue;
        int ox = w->x, oy = w->y;
        for (Wnd *p = w->parent; p; p = p->parent) { ox += p->x; oy += p->y; }
        if (px >= ox && px < ox + w->w && py >= oy && py < oy + w->hgt) return w->h;
    }
    return 0;
}
API(GetLastActivePopup) { return wnd(A(0)) ? A(0) : 0; }
API(ShowOwnedPopups) { (void)c; return 1; }
API(LockWindowUpdate) { (void)c; return 1; }
API(FlashWindow) { (void)c; return 1; }
API(ChangeWindowMessageFilterEx) { (void)c; return 1; }
API(NotifyWinEvent) { (void)c; return 0; }
API(GetComboBoxInfo) {
    Wnd *w = wnd(A(0)); u8 *cbi = P(u8, 1);
    if (!w || !cbi) return 0;
    u32 sz = 0; memcpy(&sz, cbi, 4);
    u32 width = ps_bias ? 4 : 8;
    if (sz < 40 + width * 3) return 0;
    memset(cbi + 4, 0, 36);
    i32 cw, ch; client(w, &cw, &ch);
    i32 ri[4] = {2, 2, cw > 20 ? cw - 18 : cw, ch > 4 ? ch - 2 : ch};
    i32 rb[4] = {cw > 20 ? cw - 18 : 0, 2, cw - 2, ch > 4 ? ch - 2 : ch};
    memcpy(cbi + 4, ri, 16);
    memcpy(cbi + 20, rb, 16);
    for (int i = 0; i < 3; i++) memcpy(cbi + 40 + i * width, &w->h, width);
    return 1;
}
ALIAS(SetClassLongPtrA, SetClassLongPtrW)

/* Character helpers: CharUpper/CharLower live in picosoft_console.inc */
API(IsCharLowerW) { return iswlower((wint_t)(u16)U(0)) != 0; }
API(IsCharUpperW) { return iswupper((wint_t)(u16)U(0)) != 0; }
API(IsCharAlphaW) { return iswalpha((wint_t)(u16)U(0)) != 0; }
API(IsCharAlphaNumericW) { return iswalnum((wint_t)(u16)U(0)) != 0; }
API(ToAscii) {
    u32 vk = U(0); const u8 *ks = P(u8, 2); u16 *out = P(u16, 3);
    if (!out) return 0;
    bool sh = ks && (ks[0x10] & 0x80) != 0;
    if (vk >= 'A' && vk <= 'Z') { *out = (u16)(sh ? vk : vk + 32); return 1; }
    if (vk >= '0' && vk <= '9') { static const char shd[] = ")!@#$%^&*("; *out = (u16)(sh ? shd[vk - '0'] : (char)vk); return 1; }
    if (vk == ' ' || vk == '\r' || vk == '\t' || vk == '\b') { *out = (u16)vk; return 1; }
    return 0;
}
ALIAS(ToAsciiEx, ToAscii)
API(GetKeyboardLayoutNameW) { if (!A(0)) return 0; str_cut(true, A(0), 9, "00000409"); return 1; }
API(SendInput) { (void)c; return U(0); }
API(mouse_event) { (void)c; return 0; }

/* Clipboard queries */
API(CountClipboardFormats) {
    clip_refresh();
    pthread_mutex_lock(&g_clip_mu);
    u32 n = g_clip ? 2 : 0;
    pthread_mutex_unlock(&g_clip_mu);
    return n;
}
API(GetClipboardOwner) { (void)c; return 0; }
API(SetClipboardViewer) { (void)c; return 0; }
API(ChangeClipboardChain) { (void)c; return 1; }

/* ---- 5. Real Dialog Engine (RT_DIALOG parser: DLGTEMPLATE & DLGTEMPLATEEX) ---- */
API(GetDialogBaseUnits) { return (16u << 16) | 8u; }
API(MapDialogRect) {
    i32 *r = P(i32, 1);
    if (!r) return 0;
    r[0] = (r[0] * 7 + 2) / 4; r[2] = (r[2] * 7 + 2) / 4;
    r[1] = (r[1] * 14 + 4) / 8; r[3] = (r[3] * 14 + 4) / 8;
    return 1;
}
API(CheckDlgButton) {
    Wnd *w = wnd(A(0)); if (!w) return 0;
    u64 item = api_GetDlgItem(c);
    Wnd *ch = wnd(item); if (!ch) return 0;
    send_msg(c, ch, 0x00F1, U(2), 0); /* BM_SETCHECK */
    return 1;
}
API(IsDlgButtonChecked) {
    u64 item = api_GetDlgItem(c);
    Wnd *ch = wnd(item); if (!ch) return 0;
    return send_msg(c, ch, 0x00F0, 0, 0); /* BM_GETCHECK */
}
API(CheckRadioButton) {
    Wnd *dlg = wnd(A(0)); if (!dlg) return 0;
    u32 first = U(1), last = U(2), chk = U(3);
    for (int i = 0; i < MAXW; i++) {
        Wnd *ch = g_wnd[i];
        if (!ch || ch->dead || ch->parent != dlg) continue;
        u32 cid = (u32)(ch->menu & 0xffff);
        if (cid >= first && cid <= last) send_msg(c, ch, 0x00F1, cid == chk ? 1 : 0, 0);
    }
    return 1;
}
API(GetDlgItemInt) {
    u64 item = api_GetDlgItem(c);
    Wnd *ch = wnd(item);
    bool is_signed = U(3) != 0;
    if (!ch || !ch->text || !*ch->text) { PUT(u32, 2, 0); return 0; }
    char *end = NULL;
    long long v = is_signed ? strtoll(ch->text, &end, 10) : (long long)strtoull(ch->text, &end, 10);
    bool ok = (end && end != ch->text);
    PUT(u32, 2, ok ? 1 : 0);
    return (u64)(u32)v;
}
API(SetDlgItemInt) {
    u64 item = api_GetDlgItem(c);
    Wnd *ch = wnd(item); if (!ch) return 0;
    char buf[32];
    if (U(3)) snprintf(buf, sizeof buf, "%d", I(2));
    else snprintf(buf, sizeof buf, "%u", U(2));
    free(ch->text); ch->text = strdup(buf);
    mark(ch, true);
    return 1;
}
API(SendDlgItemMessageA) {
    u64 item = api_GetDlgItem(c);
    Wnd *ch = wnd(item);
    return ch ? send_msg(c, ch, U(2), A(3), A(4)) : 0;
}

static u64 dlg_wrapper_proc(Cpu *c) {
    u64 h = A(0), wp = A(2), lp = A(3); u32 m = U(1);
    Wnd *w = wnd(h); WndExt *e = wext(w);
    if (e && e->dlg_proc) {
        u64 r = PS_CALL(c, e->dlg_proc, h, m, wp, lp);
        if (r) return r;
    }
    if (m == 0x10 && e && e->is_dlg) { /* WM_CLOSE -> IDCANCEL */
        e->dlg_res = 2; e->dlg_done = true;
        destroy(c, w);
        return 0;
    }
    return def_proc(c, h, m, wp, lp, w ? w->unicode : true);
}

static const u8 *dlg_skip_sz_or_ord(const u8 *p, u16 *ord_out, char *txt_out, size_t cap) {
    u16 w0 = 0; memcpy(&w0, p, 2);
    if (ord_out) *ord_out = 0;
    if (txt_out && cap) txt_out[0] = 0;
    if (w0 == 0x0000) return p + 2;
    if (w0 == 0xFFFF) {
        u16 o = 0; memcpy(&o, p + 2, 2);
        if (ord_out) *ord_out = o;
        return p + 4;
    }
    const u16 *ws = (const u16 *)p;
    size_t n = len16(ws);
    if (txt_out && cap) { u32 k = ps_utf16_to_8(ws, (i64)n, txt_out, (u32)(cap - 1)); txt_out[k] = 0; }
    return p + (n + 1) * 2;
}

static const char *dlg_atom_class(u16 atom) {
    switch (atom) {
    case 0x0080: return "BUTTON";
    case 0x0081: return "EDIT";
    case 0x0082: return "STATIC";
    case 0x0083: return "LISTBOX";
    case 0x0084: return "SCROLLBAR";
    case 0x0085: return "COMBOBOX";
    default: return "STATIC";
    }
}

static u64 create_dialog_from_tpl(Cpu *c, u64 hinst, const u8 *tpl, u64 owner, u64 dlg_proc, u64 init_param, bool wide) {
    if (!tpl) return 0;
    u16 sig1 = 0, sig2 = 0;
    memcpy(&sig1, tpl, 2); memcpy(&sig2, tpl + 2, 2);
    bool ex = (sig1 == 1 && sig2 == 0xFFFF);
    u32 style = 0, exstyle = 0; u16 cdit = 0; i16 dx = 0, dy = 0, dcx = 0, dcy = 0;
    const u8 *p;
    if (ex) {
        memcpy(&exstyle, tpl + 8, 4);
        memcpy(&style, tpl + 12, 4);
        memcpy(&cdit, tpl + 16, 2);
        memcpy(&dx, tpl + 18, 2); memcpy(&dy, tpl + 20, 2);
        memcpy(&dcx, tpl + 22, 2); memcpy(&dcy, tpl + 24, 2);
        p = tpl + 26;
    } else {
        memcpy(&style, tpl, 4);
        memcpy(&exstyle, tpl + 4, 4);
        memcpy(&cdit, tpl + 8, 2);
        memcpy(&dx, tpl + 10, 2); memcpy(&dy, tpl + 12, 2);
        memcpy(&dcx, tpl + 14, 2); memcpy(&dcy, tpl + 16, 2);
        p = tpl + 18;
    }
    u16 menu_ord = 0, cls_ord = 0;
    char menu_s[64], cls_s[128], title_s[256];
    p = dlg_skip_sz_or_ord(p, &menu_ord, menu_s, sizeof menu_s);
    p = dlg_skip_sz_or_ord(p, &cls_ord, cls_s, sizeof cls_s);
    p = dlg_skip_sz_or_ord(p, NULL, title_s, sizeof title_s);
    int font_pt = 8;
    char font_face[64] = "Segoe UI";
    if (style & 0x40) { /* DS_SETFONT */
        u16 pt = 0; memcpy(&pt, p, 2); p += 2;
        if (pt > 0 && pt < 72) font_pt = pt;
        if (ex) p += 4; /* weight, italic, charset */
        p = dlg_skip_sz_or_ord(p, NULL, font_face, sizeof font_face);
    }
    int px_w = (dcx * 7 + 2) / 4 + 16;
    int px_h = (dcy * 14 + 4) / 8 + 39;
    int px_x = (dx * 7 + 2) / 4;
    int px_y = (dy * 14 + 4) / 8;
    if (px_x < 0 || px_x > 1600) px_x = 80;
    if (px_y < 0 || px_y > 900) px_y = 80;
    u16 *dcls_w = wide_dup(cls_s[0] ? cls_s : "#32770");
    u16 *dtit_w = wide_dup(title_s);
    u64 dh = create(c, true, exstyle, (u64)dcls_w, (u64)dtit_w,
                    (style & ~0x10000000u) | ((style & 0x40000000u) ? 0 : 0x00C80000u),
                    px_x, px_y, px_w, px_h, (style & 0x40000000u) ? owner : 0, 0, hinst, 0);
    free(dcls_w); free(dtit_w);
    Wnd *dw = wnd(dh);
    if (!dw) return 0;
    WndExt *de = wext(dw);
    de->is_dlg = true;
    de->dlg_proc = dlg_proc;
    de->dlg_owner = owner;
    if (dw->extran >= 16) memcpy(dw->extra + 8, &dlg_proc, 8);
    dw->proc = ps_thunk_fn(dlg_wrapper_proc);
    dw->unicode = wide;
    u64 dfnt = font_new(c, true, -(font_pt * 96 / 72), 400, false, false, false, (u64)wide_dup(font_face));
    dw->font = dfnt;

    /* Create dialog child items */
    u64 first_ctl = 0;
    for (u16 i = 0; i < cdit; i++) {
        uintptr_t off = (uintptr_t)(p - tpl);
        off = (off + 3) & ~(uintptr_t)3;
        p = tpl + off;
        u32 cstyle = 0, cex = 0, cid = 0; i16 cx = 0, cy = 0, cw = 0, ch = 0;
        if (ex) {
            memcpy(&cex, p + 4, 4); memcpy(&cstyle, p + 8, 4);
            memcpy(&cx, p + 12, 2); memcpy(&cy, p + 14, 2);
            memcpy(&cw, p + 16, 2); memcpy(&ch, p + 18, 2);
            memcpy(&cid, p + 20, 4);
            p += 24;
        } else {
            memcpy(&cstyle, p, 4); memcpy(&cex, p + 4, 4);
            memcpy(&cx, p + 8, 2); memcpy(&cy, p + 10, 2);
            memcpy(&cw, p + 12, 2); memcpy(&ch, p + 14, 2);
            u16 id16 = 0; memcpy(&id16, p + 16, 2); cid = id16;
            p += 18;
        }
        u16 cc_ord = 0, ct_ord = 0;
        char cc_s[128], ct_s[256];
        p = dlg_skip_sz_or_ord(p, &cc_ord, cc_s, sizeof cc_s);
        p = dlg_skip_sz_or_ord(p, &ct_ord, ct_s, sizeof ct_s);
        u16 extra_n = 0; memcpy(&extra_n, p, 2); p += 2 + extra_n;
        const char *cname = cc_ord ? dlg_atom_class(cc_ord) : cc_s;
        u16 *wcls = wide_dup(cname), *wtxt = wide_dup(ct_s);
        u64 ch_h = create(c, true, cex, (u64)wcls, (u64)wtxt, cstyle | 0x40000000u,
                          (cx * 7 + 2) / 4, (cy * 14 + 4) / 8, (cw * 7 + 2) / 4, (ch * 14 + 4) / 8,
                          dh, cid, hinst, 0);
        free(wcls); free(wtxt);
        Wnd *cwnd = wnd(ch_h);
        if (cwnd) {
            cwnd->font = dfnt;
            if (!first_ctl && (cstyle & 0x10000u)) first_ctl = ch_h;
        }
    }
    if (dlg_proc) {
        u64 set_focus = PS_CALL(c, dlg_proc, dh, 0x0110, first_ctl, init_param); /* WM_INITDIALOG */
        if (set_focus && first_ctl) g_focus = first_ctl;
    }
    if ((style & 0x10000000u) && !dw->dead) show(c, dw, true);
    return dh;
}

static u64 run_modal_dialog(Cpu *c, u64 dh) {
    Wnd *dw = wnd(dh); WndExt *de = wext(dw);
    if (!dw || !de) return (u64)-1;
    if (!dw->shown && !de->dlg_done) show(c, dw, true);
    Msg m;
    while (!dw->dead && !de->dlg_done) {
        int r = next_msg(c, &m, NULL, 0, 0, true, true);
        if (r == 0) {
            post(c, m); /* re-post WM_QUIT for outer loop */
            break;
        }
        if (m.m == 0x100 && m.w == 0x1B) { /* Escape */
            send_msg(c, dw, 0x111, 2, 0);
            continue;
        }
        Wnd *tw = wnd(m.h);
        if (tw) call_proc(c, tw->proc, tw->h, m.m, m.w, m.l);
    }
    i64 res = de->dlg_res;
    if (!dw->dead) destroy(c, dw);
    return (u64)res;
}

AW(CreateDialogIndirectParam) {
    return create_dialog_from_tpl(c, A(0), P(u8, 1), A(2), A(3), A(4), W);
}
AW(CreateDialogParam) {
    Module *m = A(0) ? mod_of(A(0)) : ps_exe;
    u64 r = res_find(m, 5, A(1), W, 0); /* RT_DIALOG */
    if (!r) return fail(c, 1813);
    return create_dialog_from_tpl(c, A(0), m->base + ((u32 *)r)[0], A(2), A(3), A(4), W);
}
AW(DialogBoxIndirectParam) {
    u64 dh = create_dialog_from_tpl(c, A(0), P(u8, 1), A(2), A(3), A(4), W);
    return dh ? run_modal_dialog(c, dh) : (u64)-1;
}
AW(DialogBoxParam) {
    Module *m = A(0) ? mod_of(A(0)) : ps_exe;
    u64 r = res_find(m, 5, A(1), W, 0); /* RT_DIALOG */
    if (!r) return (u64)-1;
    u64 dh = create_dialog_from_tpl(c, A(0), m->base + ((u32 *)r)[0], A(2), A(3), A(4), W);
    return dh ? run_modal_dialog(c, dh) : (u64)-1;
}
API(EndDialog) {
    Wnd *dw = wnd(A(0)); WndExt *de = wext(dw);
    if (!dw || !de) return 0;
    de->dlg_res = (i64)A(1);
    de->dlg_done = true;
    show(c, dw, false);
    return 1;
}
static u64 is_dialog_msg_impl(Cpu *c) {
    Wnd *dlg = wnd(A(0)); Msg *m = P(Msg, 1);
    if (!dlg || !m) return 0;
    if (m->m == 0x100 && m->w == 0x1B) { send_msg(c, dlg, 0x111, 2, 0); return 1; }
    if (m->m == 0x100 && m->w == 0x0D) { send_msg(c, dlg, 0x111, 1, 0); return 1; }
    return 0;
}
API(MessageBoxIndirectW) {
    const u8 *p = P(u8, 0);
    if (!p) return 0;
    /* MSGBOXPARAMSW x64: 8:hwndOwner, 24:lpszText, 32:lpszCaption, 40:dwStyle */
    u64 owner = 0, text = 0, cap = 0; u32 style = 0;
    memcpy(&owner, p + 8, 8); memcpy(&text, p + 24, 8);
    memcpy(&cap, p + 32, 8); memcpy(&style, p + 40, 4);
    char *t = text > 65535 ? str_in(c, true, text) : "";
    char *k = cap > 65535 ? str_in(c, true, cap) : "";
    u32 kind = style & 15;
    static const u8 def[] = {1, 1, 3, 6, 6, 4, 2};
    return message_box(c, owner, k, t, kind, kind < sizeof def ? def[kind] : 1);
}

/* ---- 6. Real Common Controls: ImageList, StatusBar, Toolbar, Tab, TreeView, ListView, ReBar ---- */
typedef struct ImgList {
    int cx, cy;
    int n, cap;
    u32 **imgs; /* each cx*cy ARGB */
} ImgList;

API(ImageList_Create) {
    int cx = I(0), cy = I(1), init = I(3);
    if (cx <= 0) cx = 16; if (cy <= 0) cy = 16;
    ImgList *il = need(ps_bias ? ps_alloc32(sizeof *il) : calloc(1, sizeof *il));
    il->cx = cx; il->cy = cy;
    il->cap = init > 4 ? init : 8;
    il->imgs = need(calloc((size_t)il->cap, sizeof(u32 *)));
    return (u64)il;
}
API(ImageList_Destroy) {
    ImgList *il = P(ImgList, 0);
    if (!il) return 0;
    for (int i = 0; i < il->n; i++) free(il->imgs[i]);
    free(il->imgs);
    if (ps_bias) ps_free32(il); else free(il);
    return 1;
}
static int il_append_px(ImgList *il, const u32 *src, int sw, int sh, int stride, bool use_mask, u32 mask_rgb) {
    if (!il || !src || sw <= 0 || sh <= 0) return -1;
    int first = il->n;
    int count = sw >= il->cx ? sw / il->cx : 1;
    for (int k = 0; k < count; k++) {
        if (il->n >= il->cap) { il->cap *= 2; il->imgs = need(realloc(il->imgs, (size_t)il->cap * sizeof(u32 *))); }
        u32 *dst = need(calloc((size_t)il->cx * (size_t)il->cy, 4));
        int ox = k * il->cx;
        for (int y = 0; y < il->cy; y++) {
            int sy = y < sh ? y : sh - 1;
            for (int x = 0; x < il->cx; x++) {
                int sx = (ox + x < sw) ? (ox + x) : (sw - 1);
                u32 p = src[(size_t)sy * (size_t)stride + (size_t)sx];
                if (use_mask && (cr_of(p) == (mask_rgb & 0xFFFFFFu))) p = 0;
                dst[(size_t)y * (size_t)il->cx + (size_t)x] = p;
            }
        }
        il->imgs[il->n++] = dst;
    }
    return first;
}
API(ImageList_Add) {
    ImgList *il = P(ImgList, 0); Gdi *bm = gdi(A(1), G_BITMAP);
    if (!il || !bm || !bm->bm.px) return (u64)-1;
    return (u64)(i64)il_append_px(il, bm->bm.px, bm->bm.w, bm->bm.h, bm->bm.stride, false, 0);
}
API(ImageList_AddMasked) {
    ImgList *il = P(ImgList, 0); Gdi *bm = gdi(A(1), G_BITMAP); u32 mask = U(2);
    if (!il || !bm || !bm->bm.px) return (u64)-1;
    if (mask == 0xFF000000u && bm->bm.px) mask = cr_of(bm->bm.px[0]);
    return (u64)(i64)il_append_px(il, bm->bm.px, bm->bm.w, bm->bm.h, bm->bm.stride, mask != 0xFFFFFFFFu, mask);
}
API(ImageList_ReplaceIcon) {
    ImgList *il = P(ImgList, 0); int idx = I(1); Gdi *ico = gdi(A(2), G_ICON);
    if (!il) return (u64)-1;
    u32 *dst = need(calloc((size_t)il->cx * (size_t)il->cy, 4));
    if (ico && ico->bm.px && ico->bm.w > 0 && ico->bm.h > 0) {
        for (int y = 0; y < il->cy; y++) {
            int sy = y * ico->bm.h / il->cy;
            for (int x = 0; x < il->cx; x++) {
                int sx = x * ico->bm.w / il->cx;
                dst[(size_t)y * (size_t)il->cx + (size_t)x] = ico->bm.px[(size_t)sy * (size_t)ico->bm.stride + (size_t)sx];
            }
        }
    }
    if (idx < 0 || idx >= il->n) {
        if (il->n >= il->cap) { il->cap *= 2; il->imgs = need(realloc(il->imgs, (size_t)il->cap * sizeof(u32 *))); }
        idx = il->n++;
    } else free(il->imgs[idx]);
    il->imgs[idx] = dst;
    return (u64)(i64)idx;
}
API(ImageList_Remove) {
    ImgList *il = P(ImgList, 0); int idx = I(1);
    if (!il) return 0;
    if (idx == -1) { for (int i = 0; i < il->n; i++) free(il->imgs[i]); il->n = 0; return 1; }
    if (idx < 0 || idx >= il->n) return 0;
    free(il->imgs[idx]);
    for (int i = idx; i + 1 < il->n; i++) il->imgs[i] = il->imgs[i + 1];
    il->n--;
    return 1;
}
API(ImageList_GetImageCount) { ImgList *il = P(ImgList, 0); return il ? (u64)il->n : 0; }
API(ImageList_GetIconSize) { ImgList *il = P(ImgList, 0); if (!il) return 0; PUT(i32, 1, il->cx); PUT(i32, 2, il->cy); return 1; }
API(ImageList_SetIconSize) {
    ImgList *il = P(ImgList, 0); if (!il || I(1) <= 0 || I(2) <= 0) return 0;
    for (int i = 0; i < il->n; i++) free(il->imgs[i]);
    il->n = 0; il->cx = I(1); il->cy = I(2); return 1;
}
API(ImageList_GetIcon) {
    ImgList *il = P(ImgList, 0); int idx = I(1);
    if (!il || idx < 0 || idx >= il->n) return 0;
    Gdi *g = gnew(G_ICON);
    g->bm.w = il->cx; g->bm.h = il->cy; g->bm.stride = il->cx;
    g->bm.px = need(malloc((size_t)il->cx * (size_t)il->cy * 4));
    memcpy(g->bm.px, il->imgs[idx], (size_t)il->cx * (size_t)il->cy * 4);
    return gdi_add(g);
}
API(ImageList_GetImageInfo) {
    ImgList *il = P(ImgList, 0); int idx = I(1); u8 *ii = P(u8, 2);
    if (!il || !ii || idx < 0 || idx >= il->n) return 0;
    size_t off = ps_bias ? 16 : 24; /* two HBITMAPs and two ints */
    memset(ii, 0, off);
    i32 rc[4] = {0, 0, il->cx, il->cy};
    memcpy(ii + off, rc, sizeof rc);
    return 1;
}
static void il_draw_at(Dst *d, ImgList *il, int idx, int x, int y) {
    if (!il || idx < 0 || idx >= il->n) return;
    const u32 *px = il->imgs[idx];
    for (int dy = 0; dy < il->cy; dy++) {
        for (int dx = 0; dx < il->cx; dx++) {
            u32 sp = px[(size_t)dy * (size_t)il->cx + (size_t)dx];
            u32 sa = sp >> 24;
            if (!sa) continue;
            int tx = x + dx + d->ox, ty = y + dy + d->oy;
            if (tx < d->clip.l || tx >= d->clip.r || ty < d->clip.t || ty >= d->clip.b) continue;
            if (sa == 255) d->bm->px[(size_t)ty * (size_t)d->bm->stride + (size_t)tx] = sp;
            else {
                u32 dp = d->bm->px[(size_t)ty * (size_t)d->bm->stride + (size_t)tx];
                u32 ia = 255 - sa;
                u32 r = (((sp >> 16) & 255) * sa + ((dp >> 16) & 255) * ia) / 255;
                u32 g = (((sp >> 8) & 255) * sa + ((dp >> 8) & 255) * ia) / 255;
                u32 b = ((sp & 255) * sa + (dp & 255) * ia) / 255;
                d->bm->px[(size_t)ty * (size_t)d->bm->stride + (size_t)tx] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
    }
}
API(ImageList_Draw) {
    ImgList *il = P(ImgList, 0); int idx = I(1); Gdi *dc = gdi(A(2), G_DC); int x = I(3), y = I(4);
    if (!il || !dc || idx < 0 || idx >= il->n) return 0;
    Dst d; if (!dst_open(dc, &d)) return 0;
    il_draw_at(&d, il, idx, x, y);
    dst_close(&d);
    return 1;
}
API(ImageList_BeginDrag) { (void)c; return 1; }
API(ImageList_DragEnter) { (void)c; return 1; }
API(ImageList_DragMove) { (void)c; return 1; }
API(ImageList_DragShowNolock) { (void)c; return 1; }
API(ImageList_EndDrag) { (void)c; return 0; }
ALIAS(_TrackMouseEvent, TrackMouseEvent)

/* StatusBar, Toolbar, Tab, TreeView, ListView, ReBar state & rendering */
typedef struct SbState { int nparts; i32 edges[32]; char *texts[32]; int min_h; bool simple; char *simple_txt; } SbState;
typedef struct TbBtn { int bmp; int cmd; u8 state, style; char *text; } TbBtn;
typedef struct TbState { ImgList *il; int btn_w, btn_h; int n; TbBtn btns[128]; } TbState;
typedef struct TabState { int n, sel; char *labels[64]; u64 lparams[64]; ImgList *il; int img[64]; } TabState;
typedef struct TvItem { u64 h, parent; char *text; u64 lparam; int img; bool expanded; } TvItem;
typedef struct TvState { int n; TvItem items[256]; u64 sel; ImgList *il; } TvState;
typedef struct LvCol { char *text; int width; } LvCol;
typedef struct LvRow { char *cols[16]; u64 lparam; u32 state; int img; } LvRow;
typedef struct LvState { int ncols; LvCol cols[16]; int nrows; LvRow rows[512]; ImgList *il_sm, *il_lg; u32 exstyle; } LvState;
typedef struct RbState { int n; u64 child[16]; int min_h[16]; bool hidden[16]; } RbState;

enum { CK_NONE, CK_SB, CK_TB, CK_TAB, CK_TV, CK_LV, CK_RB };

static bool ctl_ext_proc(Cpu *c, Wnd *w, u32 m, u64 wp, u64 lp, u64 *out_r) {
    WndExt *e = wext(w);
    if (!e) return false;
    bool is_sb = !strcasecmp(w->cls, "msctls_statusbar32");
    bool is_tb = !strcasecmp(w->cls, "ToolbarWindow32");
    bool is_tab = !strcasecmp(w->cls, "SysTabControl32");
    bool is_tv = !strcasecmp(w->cls, "SysTreeView32");
    bool is_lv = !strcasecmp(w->cls, "SysListView32");
    bool is_rb = !strcasecmp(w->cls, "ReBarWindow32");
    if (!is_sb && !is_tb && !is_tab && !is_tv && !is_lv && !is_rb) return false;

    /* LPARAM remains a DWORD across the guest subclass chain. Only
     * convert it when the receiving control consumes it as a pointer. */
    if (ps_bias && (is_sb || is_tb || is_tab || is_rb) && m >= 0x400) lp = ptr32((u32)lp);
    if (is_sb) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(SbState))); e->ctl_kind = CK_SB; SbState *s = e->ctl; s->nparts = 1; s->edges[0] = -1; s->min_h = 22; }
        SbState *s = e->ctl;
        if (m == 0x0404) { /* SB_SETPARTS */
            int n = (int)wp; if (n > 32) n = 32; if (n < 1) n = 1;
            s->nparts = n;
            const i32 *ed = (const i32 *)lp;
            if (ed) memcpy(s->edges, ed, (size_t)n * 4);
            mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x0401 || m == 0x040B) { /* SB_SETTEXTA / SB_SETTEXTW */
            int idx = (int)(wp & 0xff);
            bool wide = (m == 0x040B);
            char *t = ((wp & 0x1000) == 0 && lp) ? str_in(c, wide, lp) : "";
            if (idx == 255) { free(s->simple_txt); s->simple_txt = strdup(t ? t : ""); }
            else if (idx < 32) { free(s->texts[idx]); s->texts[idx] = strdup(t ? t : ""); }
            mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x0402 || m == 0x040D) { /* SB_GETTEXTA / W */
            int idx = (int)(wp & 0xff); bool wide = (m == 0x040D);
            const char *t = (idx < 32 && s->texts[idx]) ? s->texts[idx] : "";
            if (lp) str_cut(wide, lp, 256, t);
            *out_r = str_units(wide, t) - 1; return true;
        }
        if (m == 0x0403 || m == 0x040C) { /* SB_GETTEXTLENGTHA / W */
            int idx = (int)(wp & 0xff); const char *t = (idx < 32 && s->texts[idx]) ? s->texts[idx] : "";
            *out_r = str_units(m == 0x040C, t) - 1; return true;
        }
        if (m == 0x0406) { /* SB_GETPARTS */
            int n = (int)wp; if (lp && n > 0) memcpy((void *)lp, s->edges, (size_t)(n < s->nparts ? n : s->nparts) * 4);
            *out_r = (u64)s->nparts; return true;
        }
        if (m == 0x040A) { /* SB_GETRECT */
            int idx = (int)wp; i32 *r = (i32 *)lp; int cw, ch; client(w, &cw, &ch);
            if (r && idx >= 0 && idx < s->nparts) {
                r[0] = idx > 0 ? s->edges[idx - 1] : 0; r[1] = 1;
                r[2] = s->edges[idx] < 0 ? cw : s->edges[idx]; r[3] = ch;
                *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x0409) { s->simple = wp != 0; mark(w, true); *out_r = 1; return true; } /* SB_SIMPLE */
        if (m == 0x0408) { s->min_h = (int)wp > 18 ? (int)wp : 18; *out_r = 0; return true; } /* SB_SETMINHEIGHT */
        if (m == 0x0407) { i32 *b = (i32 *)lp; if (b) { b[0] = 0; b[1] = 2; b[2] = 2; } *out_r = 1; return true; } /* SB_GETBORDERS */
        if (m == 0x0005) { /* WM_SIZE -> auto-dock to bottom of parent */
            if (w->parent) {
                int pw, ph; client(w->parent, &pw, &ph);
                int sh = s->min_h > 0 ? s->min_h : 22;
                w->x = 0; w->y = ph > sh ? ph - sh : 0; w->w = pw; w->hgt = sh;
            }
            mark(w, true); *out_r = 0; return true;
        }
        if (m == 0x000F) { /* WM_PAINT */
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d;
            w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (gdi(w->font, G_FONT)) dc->fnt = gdi(w->font, G_FONT);
            if (dst_open(dc, &d)) {
                fill_cr(&d, 0, 0, cw, ch, 0xF0F0F0);
                Gdi top_p = {.type = G_PEN, .color = 0xCCCCCC, .width = 1};
                line(&d, 0, 0, cw, 0, &top_p);
                dc->bkmode = 1; dc->text = 0x222222;
                if (s->simple && s->simple_txt) {
                    u16 *ws = wide_dup(s->simple_txt); i32 r[4] = {6, 2, cw - 4, ch - 1};
                    draw_text(dc, &d, ws, (i64)len16(ws), r, 32 | 4); free(ws);
                } else {
                    for (int i = 0; i < s->nparts; i++) {
                        int x0 = i > 0 ? s->edges[i - 1] : 0;
                        int x1 = (s->edges[i] < 0 || s->edges[i] > cw) ? cw : s->edges[i];
                        if (i > 0) line(&d, x0, 3, x0, ch - 3, &top_p);
                        if (s->texts[i] && *s->texts[i]) {
                            u16 *ws = wide_dup(s->texts[i]); i32 r[4] = {x0 + 6, 2, x1 - 4, ch - 1};
                            draw_text(dc, &d, ws, (i64)len16(ws), r, 32 | 4); free(ws);
                        }
                    }
                }
                dst_close(&d);
            }
            dc_free(k); *out_r = 0; return true;
        }
    }

    if (is_tb) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(TbState))); e->ctl_kind = CK_TB; TbState *s = e->ctl; s->btn_w = 24; s->btn_h = 22; }
        TbState *s = e->ctl;
        if (m == 0x0414 || m == 0x0444) { /* TB_ADDBUTTONSA / W */
            int cnt = (int)wp; const u8 *arr = (const u8 *)lp;
            /* TBBUTTON x64 is 32 bytes: 0:iBitmap(4), 4:idCommand(4), 8:fsState(1), 9:fsStyle(1), 16:dwData(8), 24:iString(8) */
            for (int i = 0; i < cnt && arr && s->n < 128; i++) {
                const u8 *b = arr + (size_t)i * (ps_bias ? 20 : 32);
                memcpy(&s->btns[s->n].bmp, b, 4);
                memcpy(&s->btns[s->n].cmd, b + 4, 4);
                s->btns[s->n].state = b[8];
                s->btns[s->n].style = b[9];
                s->n++;
            }
            mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x0413) { /* TB_ADDBITMAP */
            const u8 *ab = (const u8 *)lp;
            if (ab) {
                u64 hinst = 0, nid = 0; int width = ps_bias ? 4 : 8;
                memcpy(&hinst, ab, width); memcpy(&nid, ab + width, width);
                u64 hbm = hinst ? load_bitmap_res(mod_of(hinst), nid, true) : nid;
                Gdi *bm = gdi(hbm, G_BITMAP);
                if (bm && bm->bm.px) {
                    if (!s->il) {
                        ImgList *il = need(calloc(1, sizeof *il));
                        il->cx = 16; il->cy = 16; il->cap = 32; il->imgs = need(calloc(32, sizeof(u32 *)));
                        s->il = il;
                    }
                    int first = il_append_px(s->il, bm->bm.px, bm->bm.w, bm->bm.h, bm->bm.stride, true, cr_of(bm->bm.px[0]));
                    mark(w, true); *out_r = (u64)(i64)first; return true;
                }
            }
            *out_r = 0; return true;
        }
        if (m == 0x0430) { s->il = (ImgList *)lp; mark(w, true); *out_r = 0; return true; } /* TB_SETIMAGELIST */
        if (m == 0x0431) { *out_r = (u64)s->il; return true; } /* TB_GETIMAGELIST */
        if (m == 0x041F) { s->btn_w = (int)(lp & 0xffff); s->btn_h = (int)((lp >> 16) & 0xffff); if (s->btn_w < 16) s->btn_w = 24; if (s->btn_h < 16) s->btn_h = 22; *out_r = 1; return true; } /* TB_SETBUTTONSIZE */
        if (m == 0x043A) { *out_r = ((u32)(u16)s->btn_w) | ((u32)(u16)s->btn_h << 16); return true; } /* TB_GETBUTTONSIZE */
        if (m == 0x0418) { *out_r = (u64)s->n; return true; } /* TB_BUTTONCOUNT */
        if (m == 0x041E || m == 0x0421) { /* TB_BUTTONSTRUCTSIZE / TB_AUTOSIZE */
            if (m == 0x0421 && w->parent) {
                int pw, ph; client(w->parent, &pw, &ph);
                int th = s->btn_h + 6; if (th < 28) th = 28;
                w->w = pw; w->hgt = th;
            }
            mark(w, true); *out_r = 0; return true;
        }
        if (m == 0x041D) { /* TB_GETITEMRECT */
            int idx = (int)wp; i32 *r = (i32 *)lp;
            if (r && idx >= 0 && idx < s->n) {
                int x = 4;
                for (int i = 0; i < idx; i++) x += (s->btns[i].style & 1) ? 8 : (s->btn_w + 2);
                r[0] = x; r[1] = 2; r[2] = x + ((s->btns[idx].style & 1) ? 8 : s->btn_w); r[3] = 2 + s->btn_h;
                *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x0419) { /* TB_COMMANDTOINDEX */
            for (int i = 0; i < s->n; i++) if (s->btns[i].cmd == (int)wp) { *out_r = (u64)i; return true; }
            *out_r = (u64)-1; return true;
        }
        if (m == 0x0401 || m == 0x0402 || m == 0x0411 || m == 0x0412) { /* TB_ENABLEBUTTON / CHECKBUTTON / SETSTATE / GETSTATE */
            for (int i = 0; i < s->n; i++) if (s->btns[i].cmd == (int)wp) {
                if (m == 0x0412) { *out_r = s->btns[i].state; return true; }
                if (m == 0x0401) { if (lp) s->btns[i].state |= 4; else s->btns[i].state &= ~4u; }
                else if (m == 0x0402) { if (lp) s->btns[i].state |= 1; else s->btns[i].state &= ~1u; }
                else if (m == 0x0411) s->btns[i].state = (u8)lp;
                mark(w, true); *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x0428) { *out_r = 1; return true; } /* TB_GETROWS */
        if (m == 0x000F) { /* WM_PAINT */
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d;
            w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (dst_open(dc, &d)) {
                fill_cr(&d, 0, 0, cw, ch, 0xF3F3F3);
                Gdi sep = {.type = G_PEN, .color = 0xC8C8C8, .width = 1};
                line(&d, 0, ch - 1, cw, ch - 1, &sep);
                int x = 4;
                for (int i = 0; i < s->n && x < cw - 4; i++) {
                    if (s->btns[i].state & 8) continue; /* TBSTATE_HIDDEN */
                    if (s->btns[i].style & 1) { /* BTNS_SEP */
                        line(&d, x + 3, 4, x + 3, ch - 5, &sep);
                        x += 8;
                    } else {
                        int bw = s->btn_w, bh = s->btn_h;
                        if (s->btns[i].state & 1) fill_cr(&d, x, 2, x + bw, 2 + bh, 0xD8E6F2);
                        outline(&d, x, 2, x + bw, 2 + bh, &sep);
                        if (s->il && s->btns[i].bmp >= 0 && s->btns[i].bmp < s->il->n) {
                            il_draw_at(&d, s->il, s->btns[i].bmp, x + (bw - s->il->cx) / 2, 2 + (bh - s->il->cy) / 2);
                        } else {
                            fill_cr(&d, x + 5, 6, x + bw - 5, 2 + bh - 5, 0x8AA8C8);
                        }
                        x += bw + 2;
                    }
                }
                dst_close(&d);
            }
            dc_free(k); *out_r = 0; return true;
        }
    }

    if (is_tab) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(TabState))); e->ctl_kind = CK_TAB; }
        TabState *s = e->ctl;
        if (m == 0x1304) { *out_r = (u64)s->n; return true; } /* TCM_GETITEMCOUNT */
        if (m == 0x130B) { *out_r = (u64)s->sel; return true; } /* TCM_GETCURSEL */
        if (m == 0x130C) { int old = s->sel; s->sel = (int)wp; mark(w, true); *out_r = (u64)old; return true; } /* TCM_SETCURSEL */
        /* TCITEMA/W: three DWORDs, a text pointer, two ints and an
         * LPARAM. Only access the fields selected by the caller. */
        bool insert = m == 0x1307 || m == 0x133E;
        bool get = m == 0x1305 || m == 0x133C;
        if (insert || get || m == 0x1306 || m == 0x133D) {
            int idx = (int)wp;
            u8 *ti = (u8 *)lp;
            if (insert) {
                if (!ti || s->n >= 64) { *out_r = (u64)-1; return true; }
                if (idx < 0 || idx > s->n) idx = s->n;
                for (int i = s->n; i > idx; i--) {
                    s->labels[i] = s->labels[i - 1];
                    s->lparams[i] = s->lparams[i - 1];
                    s->img[i] = s->img[i - 1];
                }
                s->labels[idx] = NULL;
                s->lparams[idx] = 0;
                s->img[idx] = -1;
                s->n++;
            } else if (!ti || idx < 0 || idx >= s->n) { *out_r = 0; return true; }
            u32 mask;
            memcpy(&mask, ti, 4);
            int width = ps_bias ? 4 : 8, off = ps_bias ? 16 : 24;
            if (mask & 1) { /* TCIF_TEXT */
                u64 tp = 0;
                memcpy(&tp, ti + off - width, width);
                if (ps_bias) tp = ptr32((u32)tp);
                if (get) {
                    i32 cch;
                    memcpy(&cch, ti + off, 4);
                    if (tp && cch > 0) str_cut(m == 0x133C, tp, cch, s->labels[idx] ? s->labels[idx] : "");
                } else {
                    char *t = tp && tp != (ps_bias ? ptr32(UINT32_MAX) : ~0ull) ? str_in(c, m >= 0x133D, tp) : "";
                    free(s->labels[idx]);
                    s->labels[idx] = strdup(t ? t : "");
                }
            }
            if (get) {
                if (mask & 2) memcpy(ti + off + 4, &s->img[idx], 4);
                if (mask & 8) memcpy(ti + off + 8, &s->lparams[idx], width);
            } else {
                if (mask & 2) memcpy(&s->img[idx], ti + off + 4, 4);
                if (mask & 8) memcpy(&s->lparams[idx], ti + off + 8, width);
                mark(w, true);
            }
            *out_r = insert ? (u64)idx : 1;
            return true;
        }
        if (m == 0x132C) { *out_r = s->n ? 1 : 0; return true; } /* TCM_GETROWCOUNT */
        if (m == 0x1329) { *out_r = (22u << 16) | 100u; return true; } /* TCM_SETITEMSIZE */
        if (m == 0x130D) { *out_r = (u64)-1; return true; } /* TCM_HITTEST */
        if (m == 0x1308) { /* TCM_DELETEITEM */
            int idx = (int)wp;
            if (idx >= 0 && idx < s->n) {
                free(s->labels[idx]);
                for (int i = idx; i + 1 < s->n; i++) { s->labels[i] = s->labels[i + 1]; s->lparams[i] = s->lparams[i + 1]; s->img[i] = s->img[i + 1]; }
                s->n--; if (s->sel >= s->n) s->sel = s->n > 0 ? s->n - 1 : 0;
                mark(w, true); *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x1309) { for (int i = 0; i < s->n; i++) free(s->labels[i]); s->n = 0; s->sel = 0; mark(w, true); *out_r = 1; return true; } /* TCM_DELETEALLITEMS */
        if (m == 0x1328) { /* TCM_ADJUSTRECT */
            i32 *r = (i32 *)lp;
            if (r) { if (wp) { r[0] -= 2; r[1] -= 24; r[2] += 2; r[3] += 2; } else { r[0] += 2; r[1] += 24; r[2] -= 2; r[3] -= 2; } }
            *out_r = 0; return true;
        }
        if (m == 0x130A) { /* TCM_GETITEMRECT */
            int idx = (int)wp; i32 *r = (i32 *)lp;
            if (r && idx >= 0 && idx < s->n) { r[0] = 2 + idx * 100; r[1] = 2; r[2] = 2 + (idx + 1) * 100; r[3] = 24; *out_r = 1; return true; }
            *out_r = 0; return true;
        }
        if (m == 0x1303) { s->il = (ImgList *)lp; *out_r = 0; return true; }
        if (m == 0x1302) { *out_r = (u64)s->il; return true; }
        if (m == 0x000F) { /* WM_PAINT */
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d;
            w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (gdi(w->font, G_FONT)) dc->fnt = gdi(w->font, G_FONT);
            if (dst_open(dc, &d)) {
                fill_cr(&d, 0, 0, cw, ch, 0xEAEAEA);
                Gdi pen = {.type = G_PEN, .color = 0xB0B0B0, .width = 1};
                dc->bkmode = 1; dc->text = 0x222222;
                int x = 2;
                for (int i = 0; i < s->n && x < cw - 4; i++) {
                    int tw = 100;
                    fill_cr(&d, x, 2, x + tw, 24, i == s->sel ? 0xFFFFFF : 0xE0E0E0);
                    outline(&d, x, 2, x + tw, 24, &pen);
                    if (s->labels[i]) {
                        u16 *ws = wide_dup(s->labels[i]); i32 r[4] = {x + 6, 3, x + tw - 4, 23};
                        draw_text(dc, &d, ws, (i64)len16(ws), r, 32 | 4); free(ws);
                    }
                    x += tw + 2;
                }
                dst_close(&d);
            }
            dc_free(k); *out_r = 0; return true;
        }
    }

    if (is_tv) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(TvState))); e->ctl_kind = CK_TV; }
        TvState *s = e->ctl;
        if (m == 0x1100 || m == 0x1132) { /* TVM_INSERTITEMA / W */
            const u8 *ins = (const u8 *)lp;
            if (!ins || s->n >= 256) { *out_r = 0; return true; }
            u64 parent = 0, tp = 0, lparam = 0;
            memcpy(&parent, ins, 8);
            /* TVITEMEX starts at offset 16: +24 = pszText (offset 40), +48 = lParam (offset 64) */
            memcpy(&tp, ins + 40, 8); memcpy(&lparam, ins + 64, 8);
            TvItem *it = &s->items[s->n++];
            it->h = 0x06000000u + (u64)s->n;
            it->parent = (parent >= 0xFFFF0000u) ? 0 : parent;
            char *t = tp ? str_in(c, m == 0x1132, tp) : "";
            it->text = strdup(t ? t : "");
            it->lparam = lparam; it->expanded = true;
            if (!s->sel) s->sel = it->h;
            mark(w, true); *out_r = it->h; return true;
        }
        if (m == 0x110B) { /* TVM_SELECTITEM */
            if (wp == 9) { s->sel = lp; mark(w, true); }
            *out_r = 1; return true;
        }
        if (m == 0x110A) { /* TVM_GETNEXTITEM */
            if (wp == 0) { *out_r = s->n ? s->items[0].h : 0; return true; }
            if (wp == 9) { *out_r = s->sel; return true; }
            for (int i = 0; i < s->n; i++) {
                if (wp == 1 && i > 0 && s->items[i - 1].h == lp && s->items[i].parent == s->items[i - 1].parent) { *out_r = s->items[i].h; return true; }
                if (wp == 4 && s->items[i].parent == lp) { *out_r = s->items[i].h; return true; }
                if (wp == 3 && s->items[i].h == lp) { *out_r = s->items[i].parent; return true; }
            }
            *out_r = 0; return true;
        }
        if (m == 0x110C || m == 0x113E) { /* TVM_GETITEMA / W */
            u8 *ti = (u8 *)lp; u64 ih = 0;
            if (ti) memcpy(&ih, ti + 8, 8);
            for (int i = 0; i < s->n; i++) if (s->items[i].h == ih) {
                u32 mask = 0; memcpy(&mask, ti, 4);
                if (mask & 4) memcpy(ti + 48, &s->items[i].lparam, 8);
                if (mask & 1) {
                    u64 tp = 0; u32 cch = 0; memcpy(&tp, ti + 24, 8); memcpy(&cch, ti + 32, 4);
                    if (tp && cch) str_cut(m == 0x113E, tp, cch, s->items[i].text);
                }
                *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x1105) { *out_r = (u64)s->n; return true; }
        if (m == 0x1101) { s->n = 0; s->sel = 0; mark(w, true); *out_r = 1; return true; }
        if (m == 0x1102 || m == 0x1114 || m == 0x1109) { *out_r = 1; return true; }
        if (m == 0x000F) { /* WM_PAINT */
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d;
            w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (gdi(w->font, G_FONT)) dc->fnt = gdi(w->font, G_FONT);
            if (dst_open(dc, &d)) {
                fill_cr(&d, 0, 0, cw, ch, 0xFFFFFF);
                Gdi bdr = {.type = G_PEN, .color = 0xB0B0B0, .width = 1};
                outline(&d, 0, 0, cw, ch, &bdr);
                dc->bkmode = 1;
                int y = 3;
                for (int i = 0; i < s->n && y < ch - 2; i++) {
                    int indent = s->items[i].parent ? 18 : 6;
                    bool sel = (s->items[i].h == s->sel);
                    if (sel) fill_cr(&d, 2, y, cw - 2, y + 18, 0xD77800);
                    dc->text = sel ? 0xFFFFFF : 0x1A1A1A;
                    u16 *ws = wide_dup(s->items[i].text);
                    i32 r[4] = {indent, y, cw - 4, y + 18};
                    draw_text(dc, &d, ws, (i64)len16(ws), r, 32 | 4);
                    free(ws);
                    y += 18;
                }
                dst_close(&d);
            }
            dc_free(k); *out_r = 0; return true;
        }
    }

    if (is_lv) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(LvState))); e->ctl_kind = CK_LV; }
        LvState *s = e->ctl;
        if (m == 0x101B || m == 0x1061) { /* LVM_INSERTCOLUMNA / W */
            int idx = (int)wp; const u8 *lc = (const u8 *)lp;
            if (!lc || s->ncols >= 16) { *out_r = (u64)-1; return true; }
            if (idx < 0 || idx > s->ncols) idx = s->ncols;
            for (int i = s->ncols; i > idx; i--) s->cols[i] = s->cols[i - 1];
            i32 cx = 120; u64 tp = 0;
            memcpy(&cx, lc + 8, 4); memcpy(&tp, lc + 16, 8);
            char *t = tp ? str_in(c, m == 0x1061, tp) : "";
            s->cols[idx].text = strdup(t ? t : "");
            s->cols[idx].width = cx > 10 ? cx : 120;
            s->ncols++; mark(w, true); *out_r = (u64)idx; return true;
        }
        if (m == 0x1007 || m == 0x104D) { /* LVM_INSERTITEMA / W */
            const u8 *li = (const u8 *)lp;
            if (!li || s->nrows >= 512) { *out_r = (u64)-1; return true; }
            int idx = 0; memcpy(&idx, li + 4, 4);
            if (idx < 0 || idx > s->nrows) idx = s->nrows;
            for (int i = s->nrows; i > idx; i--) s->rows[i] = s->rows[i - 1];
            memset(&s->rows[idx], 0, sizeof s->rows[idx]);
            u64 tp = 0; memcpy(&tp, li + 24, 8);
            if (tp == ~0ull) s->rows[idx].cols[0] = NULL; /* LPSTR_TEXTCALLBACK */
            else { char *t = tp ? str_in(c, m == 0x104D, tp) : ""; s->rows[idx].cols[0] = strdup(t ? t : ""); }
            memcpy(&s->rows[idx].lparam, li + 40, 8);
            s->nrows++; mark(w, true); *out_r = (u64)idx; return true;
        }
        if (m == 0x1006 || m == 0x104C) { /* LVM_SETITEMA / W */
            const u8 *li = (const u8 *)lp;
            if (!li) { *out_r = 0; return true; }
            int idx = 0, sub = 0; memcpy(&idx, li + 4, 4); memcpy(&sub, li + 8, 4);
            if (idx >= 0 && idx < s->nrows && sub >= 0 && sub < 16) {
                u32 mask = 0; memcpy(&mask, li, 4);
                if (mask & 1) {
                    u64 tp = 0; memcpy(&tp, li + 24, 8);
                    char *t = (tp && tp != ~0ull) ? str_in(c, m == 0x104C, tp) : "";
                    free(s->rows[idx].cols[sub]); s->rows[idx].cols[sub] = strdup(t ? t : "");
                }
                mark(w, true); *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x1019 || m == 0x105F) { /* LVM_GETCOLUMNA / W */
            int idx = (int)wp; u8 *lc = (u8 *)lp;
            if (!lc || idx < 0 || idx >= s->ncols) { *out_r = 0; return true; }
            u32 mask = 0; memcpy(&mask, lc, 4);
            if (mask & 2) memcpy(lc + 8, &s->cols[idx].width, 4); /* LVCF_WIDTH */
            if (mask & 4) { /* LVCF_TEXT */
                u64 tp = 0; i32 cch = 0; memcpy(&tp, lc + 16, 8); memcpy(&cch, lc + 24, 4);
                if (tp && cch > 0) str_cut(m == 0x105F, tp, (u32)cch, s->cols[idx].text ? s->cols[idx].text : "");
            }
            if (mask & 8) memcpy(lc + 28, &idx, 4); /* LVCF_SUBITEM */
            if (mask & 0x20) memcpy(lc + 36, &idx, 4); /* LVCF_ORDER */
            *out_r = 1; return true;
        }
        if (m == 0x101A || m == 0x1060) { /* LVM_SETCOLUMNA / W */
            int idx = (int)wp; const u8 *lc = (const u8 *)lp;
            if (!lc || idx < 0 || idx >= s->ncols) { *out_r = 0; return true; }
            u32 mask = 0; memcpy(&mask, lc, 4);
            if (mask & 2) memcpy(&s->cols[idx].width, lc + 8, 4);
            if (mask & 4) {
                u64 tp = 0; memcpy(&tp, lc + 16, 8);
                if (tp) { free(s->cols[idx].text); s->cols[idx].text = strdup(str_in(c, m == 0x1060, tp)); }
            }
            mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x101C) { /* LVM_DELETECOLUMN */
            int idx = (int)wp;
            if (idx < 0 || idx >= s->ncols) { *out_r = 0; return true; }
            free(s->cols[idx].text);
            for (int i = idx; i + 1 < s->ncols; i++) s->cols[i] = s->cols[i + 1];
            s->ncols--; mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x101D) { int idx = (int)wp; *out_r = (idx >= 0 && idx < s->ncols) ? (u64)s->cols[idx].width : 0; return true; } /* LVM_GETCOLUMNWIDTH */
        if (m == 0x101E) { int idx = (int)wp; if (idx >= 0 && idx < s->ncols) { s->cols[idx].width = (int)lp > 10 ? (int)lp : 100; mark(w, true); *out_r = 1; } else *out_r = 0; return true; } /* LVM_SETCOLUMNWIDTH */
        if (m == 0x100C) { /* LVM_GETNEXTITEM */
            int start = (int)wp; u32 fl = (u32)lp;
            for (int i = start + 1; i < s->nrows; i++) {
                if (!fl || ((fl & 2) && (s->rows[i].state & 2)) || ((fl & 1) && (s->rows[i].state & 1))) { *out_r = (u64)i; return true; }
            }
            *out_r = (u64)-1; return true;
        }
        if (m == 0x102B) { /* LVM_SETITEMSTATE */
            int idx = (int)wp; const u8 *li = (const u8 *)lp;
            if (li) {
                u32 st = 0, msk = 0; memcpy(&st, li + 12, 4); memcpy(&msk, li + 16, 4);
                if (idx == -1) { for (int i = 0; i < s->nrows; i++) s->rows[i].state = (s->rows[i].state & ~msk) | (st & msk); }
                else if (idx >= 0 && idx < s->nrows) s->rows[idx].state = (s->rows[idx].state & ~msk) | (st & msk);
                mark(w, true); *out_r = 1; return true;
            }
            *out_r = 0; return true;
        }
        if (m == 0x102C) { int idx = (int)wp; *out_r = (idx >= 0 && idx < s->nrows) ? (s->rows[idx].state & (u32)lp) : 0; return true; }
        if (m == 0x1032) { int cnt = 0; for (int i = 0; i < s->nrows; i++) if (s->rows[i].state & 2) cnt++; *out_r = (u64)cnt; return true; }
        if (m == 0x102F) { /* LVM_SETITEMCOUNT */
            int cnt = (int)wp; if (cnt < 0) cnt = 0; if (cnt > 512) cnt = 512;
            while (s->nrows < cnt) { memset(&s->rows[s->nrows], 0, sizeof s->rows[0]); s->nrows++; }
            s->nrows = cnt; mark(w, true); *out_r = 1; return true;
        }
        if (m == 0x1004) { *out_r = (u64)s->nrows; return true; } /* LVM_GETITEMCOUNT */
        if (m == 0x1009) { s->nrows = 0; mark(w, true); *out_r = 1; return true; } /* LVM_DELETEALLITEMS */
        if (m == 0x1003) { if (wp == 1) s->il_sm = (ImgList *)lp; else s->il_lg = (ImgList *)lp; *out_r = 0; return true; }
        if (m == 0x1036) { u32 old = s->exstyle; s->exstyle = (u32)lp; *out_r = old; return true; }
        if (m == 0x000F) { /* WM_PAINT */
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d;
            w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (gdi(w->font, G_FONT)) dc->fnt = gdi(w->font, G_FONT);
            if (dst_open(dc, &d)) {
                fill_cr(&d, 0, 0, cw, ch, 0xFFFFFF);
                Gdi bdr = {.type = G_PEN, .color = 0xCCCCCC, .width = 1};
                outline(&d, 0, 0, cw, ch, &bdr);
                int y = 1;
                if (s->ncols > 0) {
                    fill_cr(&d, 1, 1, cw - 1, 22, 0xF0F0F0);
                    line(&d, 1, 22, cw - 1, 22, &bdr);
                    dc->bkmode = 1; dc->text = 0x222222;
                    int x = 4;
                    for (int c0 = 0; c0 < s->ncols && x < cw; c0++) {
                        u16 *ws = wide_dup(s->cols[c0].text ? s->cols[c0].text : "");
                        i32 r[4] = {x, 2, x + s->cols[c0].width - 4, 21};
                        draw_text(dc, &d, ws, (i64)len16(ws), r, 32 | 4); free(ws);
                        x += s->cols[c0].width;
                        line(&d, x - 2, 2, x - 2, 22, &bdr);
                    }
                    y = 24;
                }
                dc->bkmode = 1; dc->text = 0x1A1A1A;
                for (int r0 = 0; r0 < s->nrows && y < ch - 2; r0++) {
                    int x = 4;
                    int nc = s->ncols > 0 ? s->ncols : 1;
                    for (int c0 = 0; c0 < nc && x < cw; c0++) {
                        int colw = s->ncols > 0 ? s->cols[c0].width : cw - 8;
                        const char *cell = s->rows[r0].cols[c0];
                        char cbuf[256] = "";
                        if (!cell && w->parent) {
                            /* Request LVN_GETDISPINFOW (-177) from parent */
                            u16 wtmp[128] = {0};
                            u8 nmdi[128] = {0};
                            u64 id_from = w->menu & 0xffff; i32 code = -177;
                            memcpy(nmdi + 0, &w->h, 8); memcpy(nmdi + 8, &id_from, 8); memcpy(nmdi + 16, &code, 4);
                            u32 mask = 1; i32 iitem = r0, isub = c0; u64 ptxt = (u64)wtmp; i32 cch = 128;
                            memcpy(nmdi + 24, &mask, 4); memcpy(nmdi + 28, &iitem, 4); memcpy(nmdi + 32, &isub, 4);
                            memcpy(nmdi + 48, &ptxt, 8); memcpy(nmdi + 56, &cch, 4);
                            memcpy(nmdi + 64, &s->rows[r0].lparam, 8);
                            send_msg(c, w->parent, 0x004E, id_from, (u64)nmdi);
                            memcpy(&ptxt, nmdi + 48, 8);
                            if (ptxt && ptxt != ~0ull) {
                                u32 k8 = ps_utf16_to_8((const u16 *)ptxt, -1, cbuf, sizeof cbuf - 1);
                                cbuf[k8] = 0; cell = cbuf;
                            }
                        }
                        if (cell && *cell) {
                            u16 *ws = wide_dup(cell);
                            i32 rc[4] = {x, y, x + colw - 4, y + 18};
                            draw_text(dc, &d, ws, (i64)len16(ws), rc, 32 | 4); free(ws);
                        }
                        x += colw;
                    }
                    y += 19;
                }
                dst_close(&d);
            }
            dc_free(k); *out_r = 0; return true;
        }
    }

    if (is_rb) {
        if (!e->ctl) { e->ctl = need(calloc(1, sizeof(RbState))); e->ctl_kind = CK_RB; }
        RbState *s = e->ctl;
        bool layout = false;
        if (m == 0x0401 || m == 0x040A) { /* RB_INSERTBANDA / W */
            const u8 *rb = (const u8 *)lp;
            if (rb && s->n < 16) {
                u32 fmask = 0; u64 ch_h = 0; u32 cy = 28;
                memcpy(&fmask, rb + 4, 4);
                /* REBARBANDINFOW x64: 0:cbSize, 4:fMask, 8:fStyle, 12:clrFore, 16:clrBack, 24:lpText, 32:cch, 36:iImage, 40:hwndChild, 48:cxMinChild, 52:cyMinChild, 56:cx */
                memcpy(&ch_h, rb + (ps_bias ? 32 : 40), ps_bias ? 4 : 8);
                memcpy(&cy, rb + (ps_bias ? 40 : 52), 4);
                u32 fstyle = 0; memcpy(&fstyle, rb + 8, 4);
                s->child[s->n] = (fmask & 0x10) ? ch_h : 0;
                s->min_h[s->n] = ((fmask & 0x20) && cy >= 18 && cy < 200) ? (int)cy : 28;
                s->hidden[s->n] = (fstyle & 0x08) != 0; /* RBBS_HIDDEN */
                s->n++;
                layout = true;
            }
            *out_r = 1;
        } else if (m == 0x040B || m == 0x0406) { /* RB_SETBANDINFOW / A */
            int idx = (int)wp; const u8 *rb = (const u8 *)lp;
            if (rb && idx >= 0 && idx < s->n) {
                u32 fmask = 0, fstyle = 0, cy = 28; u64 ch_h = 0;
                memcpy(&fmask, rb + 4, 4); memcpy(&fstyle, rb + 8, 4);
                memcpy(&ch_h, rb + (ps_bias ? 32 : 40), ps_bias ? 4 : 8); memcpy(&cy, rb + (ps_bias ? 40 : 52), 4);
                if (fmask & 0x10) s->child[idx] = ch_h;
                if ((fmask & 0x20) && cy >= 18 && cy < 200) s->min_h[idx] = (int)cy;
                if (fmask & 0x01) s->hidden[idx] = (fstyle & 0x08) != 0;
                layout = true;
            }
            *out_r = 1;
        } else if (m == 0x0423) { /* RB_SHOWBAND */
            int idx = (int)wp; if (idx >= 0 && idx < s->n) { s->hidden[idx] = !lp; layout = true; }
            *out_r = 1;
        } else if (m == 0x040C) { *out_r = (u64)s->n; return true; }
        else if (m == 0x041B) { int h = 0; for (int i = 0; i < s->n; i++) if (!s->hidden[i]) h += s->min_h[i]; *out_r = (u64)h; return true; }
        else if (m == 0x0409) { /* RB_GETRECT */
            int idx = (int)wp; i32 *r = (i32 *)lp;
            if (r && idx >= 0 && idx < s->n) {
                int y = 0; for (int i = 0; i < idx; i++) if (!s->hidden[i]) y += s->min_h[i];
                r[0] = 0; r[1] = y; r[2] = w->w; r[3] = y + (s->hidden[idx] ? 0 : s->min_h[idx]);
                *out_r = 1; return true;
            }
            *out_r = 0; return true;
        } else if (m == 0x041A) { int idx = (int)wp; *out_r = (idx >= 0 && idx < s->n) ? (u64)s->min_h[idx] : 28; return true; }
        else if (m == 0x0404) { *out_r = 1; return true; }
        else if (m == 0x0005) { layout = true; *out_r = 0; }
        else if (m == 0x000F) {
            Gdi *dc = dc_new(w); u64 k = gdi_add(dc); Dst d; w->dirty = w->erase = false;
            int cw, ch; client(w, &cw, &ch);
            if (dst_open(dc, &d)) { fill_cr(&d, 0, 0, cw, ch, 0xF3F3F3); dst_close(&d); }
            dc_free(k); *out_r = 0; return true;
        } else return false;
        if (layout) {
            int pw = w->w;
            if (w->parent) { int a, b; client(w->parent, &a, &b); if (a > 0) pw = a; }
            int y = 0;
            for (int i = 0; i < s->n; i++) {
                if (s->hidden[i]) { Wnd *cw = wnd(s->child[i]); if (cw) cw->shown = false; continue; }
                int bh = s->min_h[i] > 0 ? s->min_h[i] : 28;
                Wnd *cw = wnd(s->child[i]);
                if (cw) {
                    cw->x = 0; cw->y = y; cw->w = pw; cw->hgt = bh; cw->shown = true;
                    mark(cw, true);
                }
                y += bh;
            }
            int old_h = w->hgt;
            w->w = pw; w->hgt = y;
            mark(w, true);
            if (old_h != y && m != 0x0005 && w->parent) {
                u64 id_from = w->menu & 0xffff;
                u64 nmh[] = {w->h, id_from, (u32)-831}; /* RBN_HEIGHTCHANGE */
                if (ps_bias) {
                    u32 *hdr = need(ps_alloc32(12));
                    for (int i = 0; i < 3; i++) hdr[i] = (u32)nmh[i];
                    send_msg(c, w->parent, 0x004E, id_from, (u64)hdr);
                    ps_free32(hdr);
                } else send_msg(c, w->parent, 0x004E, id_from, (u64)nmh);
            }
        }
        return true;
    }
    return false;
}

API(CreateStatusWindowW) {
    u64 h = create(c, true, 0, (u64)u"msctls_statusbar32", A(1), U(0) | 0x40000000u, 0, 0, 0, 22, A(2), A(3), 0, 0);
    Wnd *w = wnd(h);
    if (w && w->parent) send_msg(c, w, 5, 0, 0);
    return h;
}
API(CreateToolbarEx) {
    u64 h = create(c, true, 0, (u64)u"ToolbarWindow32", 0, U(1) | 0x40000000u, 0, 0, 400, 28, A(0), A(2), 0, 0);
    Wnd *w = wnd(h);
    if (w) {
        int nb = I(7);
        if (nb > 0 && A(6)) send_msg(c, w, 0x0444, (u64)nb, A(6));
        send_msg(c, w, 0x0421, 0, 0);
    }
    return h;
}
API(TaskDialogIndirect) {
    const u8 *tc = P(u8, 0);
    if (!tc) return 0x80070057u;
    PUT(i32, 1, 1); /* IDOK */
    PUT(i32, 2, 0);
    PUT(i32, 3, 0);
    return 0;
}
API(PropertySheetW) { (void)c; return 0; }

/* ---- 7. UXTheme, DWMAPI, IMM32, ComDlg32 ---- */
static u64 ux_open_theme(Cpu *c) {
    char *cls = A(1) ? str_in(c, true, A(1)) : "";
    return (u64)strdup(cls ? cls : "");
}
static u64 ux_close_theme(Cpu *c) { free(P(void, 0)); return 0; }
API(IsAppThemed) { return 1; }
API(GetThemeColor) {
    int prop = I(3);
    u32 col = (prop == 3803) ? 0x1A1A1A : 0xF0F0F0; /* TMT_TEXTCOLOR vs TMT_FILLCOLOR */
    PUT(u32, 4, col);
    return 0;
}
API(GetThemeFont) {
    u8 *lf = P(u8, 5);
    if (!lf) return 0x80070057u;
    memset(lf, 0, 92);
    i32 h = -12, wt = 400;
    memcpy(lf, &h, 4); memcpy(lf + 16, &wt, 4);
    str_cut(true, (u64)(lf + 28), 32, "Segoe UI");
    return 0;
}
API(GetThemePartSize) {
    i32 *sz = P(i32, 6);
    if (sz) { sz[0] = 16; sz[1] = 16; }
    return 0;
}
API(GetThemeBackgroundContentRect) {
    const i32 *in = P(i32, 4); i32 *out = P(i32, 5);
    if (!in || !out) return 0x80070057u;
    memcpy(out, in, 16);
    return 0;
}
API(DrawThemeBackground) {
    Gdi *dc = gdi(A(1), G_DC); const i32 *r = P(i32, 4);
    if (!dc || !r) return 0x80070057u;
    Dst d; if (!dst_open(dc, &d)) return 0;
    fill_cr(&d, r[0], r[1], r[2], r[3], 0xF0F0F0);
    dst_close(&d);
    return 0;
}
API(DrawThemeTextEx) {
    Gdi *dc = gdi(A(1), G_DC); const u16 *s = P(u16, 4); i32 n = I(5); u32 flags = U(6); i32 *r = P(i32, 7);
    if (!dc || !s || !r) return 0x80070057u;
    Dst d; if (!dst_open(dc, &d)) return 0;
    draw_text(dc, &d, s, n < 0 ? (i64)len16(s) : n, r, flags);
    dst_close(&d);
    return 0;
}
API(DrawThemeParentBackground) {
    Wnd *w = wnd(A(0)); Gdi *dc = gdi(A(1), G_DC); const i32 *r = P(i32, 2);
    if (!w || !dc) return 0x80070057u;
    Dst d; if (!dst_open(dc, &d)) return 0;
    int cw, ch; client(w, &cw, &ch);
    fill_cr(&d, r ? r[0] : 0, r ? r[1] : 0, r ? r[2] : cw, r ? r[3] : ch, sys_color(15));
    dst_close(&d);
    return 0;
}
API(EnableThemeDialogTexture) { (void)c; return 0; }
API(GetThemeTransitionDuration) { PUT(u32, 5, 0); return 0; }

typedef struct BufPaint { Gdi *dst_dc; u64 mem_dc, bm, old_bm; i32 r[4]; } BufPaint;
API(BeginBufferedPaint) {
    Gdi *dc = gdi(A(0), G_DC); const i32 *r = P(i32, 1); u64 *out_dc = P(u64, 4);
    if (!dc || !r || !out_dc) return 0;
    int w = r[2] - r[0], h = r[3] - r[1];
    if (w <= 0 || h <= 0) return 0;
    BufPaint *bp = need(calloc(1, sizeof *bp));
    bp->dst_dc = dc; memcpy(bp->r, r, 16);
    Gdi *mdc = dc_new(NULL);
    Gdi *bm = gnew(G_BITMAP);
    bm->bm.w = w; bm->bm.h = h; bm->bm.stride = w; bm->bpp = 32; bm->pitch = w * 4;
    bm->bm.px = need(calloc((size_t)w * (size_t)h, 4));
    mdc->sbm = bm; mdc->ox = -r[0]; mdc->oy = -r[1];
    bp->mem_dc = gdi_add(mdc); bp->bm = gdi_add(bm);
    *out_dc = bp->mem_dc;
    return (u64)bp;
}
API(EndBufferedPaint) {
    BufPaint *bp = P(BufPaint, 0); bool copy = U(1) != 0;
    if (!bp) return 0x80070057u;
    Gdi *mdc = gdi(bp->mem_dc, G_DC);
    if (copy && mdc && bp->dst_dc) {
        int w = bp->r[2] - bp->r[0], h = bp->r[3] - bp->r[1];
        blit(bp->dst_dc, bp->r[0], bp->r[1], w, h, mdc, bp->r[0], bp->r[1], w, h, 0x00CC0020u, -1, -1);
    }
    dc_free(bp->mem_dc);
    Gdi *bm = gdi(bp->bm, G_BITMAP);
    if (bm) { free(bm->bm.px); g_gdi[((u32)bp->bm - 0x01000000u) / 4] = NULL; free(bm); }
    free(bp);
    return 0;
}
API(GetBufferedPaintBits) {
    BufPaint *bp = P(BufPaint, 0);
    if (!bp) return 0x80070057u;
    Gdi *bm = gdi(bp->bm, G_BITMAP);
    if (!bm) return 0x80004005u;
    PUT(u64, 1, (u64)bm->bm.px);
    PUT(i32, 2, bm->bm.stride);
    return 0;
}
API(BeginBufferedAnimation) {
    /* Fall back cleanly to non-animated buffered paint */
    if (A(7)) *P(u64, 7) = 0;
    if (A(6)) *P(u64, 6) = 0;
    return 0;
}
API(EndBufferedAnimation) { (void)c; return 0; }
API(BufferedPaintRenderAnimation) { (void)c; return 0; }
API(BufferedPaintStopAllAnimations) { (void)c; return 0; }

API(DwmGetColorizationColor) { PUT(u32, 0, 0xFF0078D7u); PUT(u32, 1, 0); return 0; }

/* IMM32 */
API(ImmGetContext) { return wnd(A(0)) ? (0x07000000u | (A(0) & 0xffffu)) : 0; }
API(ImmReleaseContext) { return 1; }
API(ImmGetCompositionStringW) { (void)c; return 0; }
API(ImmSetCompositionStringW) { (void)c; return 0; }
API(ImmSetCompositionWindow) { (void)c; return 1; }
API(ImmSetCompositionFontW) { (void)c; return 1; }
API(ImmSetCompositionFontA) { (void)c; return 1; }
API(ImmSetCandidateWindow) { (void)c; return 1; }
API(ImmNotifyIME) { (void)c; return 1; }
API(ImmEscapeW) { (void)c; return 0; }

/* ComDlg32 (ChooseColor, ChooseFont, PrintDlg, PageSetupDlg — cancel cleanly headless) */
API(ChooseColorA) { t_dlg_err = 0; return 0; }
API(ChooseFontA) { t_dlg_err = 0; return 0; }
API(PrintDlgW) { t_dlg_err = 0; return 0; }
API(PageSetupDlgW) { t_dlg_err = 0; return 0; }

/* ---- 8. Generic Headless Input Automation (PICOSOFT_HEADLESS_SCRIPT, zero per-app special cases) ---- */
static void headless_script_step(Cpu *c, u64 now_ns_val) {
    static bool loaded, done, ctrl_held;
    static char *lines[256];
    static int nlines, cur;
    static u64 next_at;
    if (done) return;
    if (!loaded) {
        loaded = true;
        const char *sp = getenv("PICOSOFT_HEADLESS_SCRIPT");
        if (!sp || !*sp) { done = true; return; }
        FILE *f = fopen(sp, "r");
        if (!f) { done = true; return; }
        char buf[512];
        while (nlines < 256 && fgets(buf, sizeof buf, f)) {
            char *p = buf; while (*p == 32 || *p == 9) p++;
            size_t l = strlen(p); while (l && (p[l - 1] == 13 || p[l - 1] == 10)) p[--l] = 0;
            if (!*p || *p == 35) continue;
            lines[nlines++] = strdup(p);
        }
        fclose(f);
        next_at = now_ns_val + 250000000ULL;
    }
    if (now_ns_val < next_at) return;
    if (ctrl_held) { g_keys[0x11] = 0; g_keys[0xA2] = 0; ctrl_held = false; }
    if (cur >= nlines) { done = true; return; }
    char *cmd = lines[cur++];
    Wnd *target = wnd(g_focus);
    if (!target) target = wnd(g_active);
    if (!target) { for (int i = MAXW - 1; i >= 0; i--) if (g_wnd[i] && !g_wnd[i]->dead && !g_wnd[i]->parent && g_wnd[i]->shown) { target = g_wnd[i]; break; } }

    if (!strncmp(cmd, "wait ", 5)) {
        next_at = now_ns_val + (u64)atoi(cmd + 5) * 1000000ULL;
    } else if (!strncmp(cmd, "shot ", 5)) {
        for (int i = MAXW - 1; i >= 0; i--) {
            Wnd *w = g_wnd[i];
            if (w && !w->dead && !w->parent && w->shown && w->state != 1 && w->bm.px) {
                snapshot_with_menubar(w);
                write_png(cmd + 5, g_shot, g_shot_w, g_shot_h, g_shot_w);
                break;
            }
        }
        next_at = now_ns_val + 50000000ULL;
    } else if (!strncmp(cmd, "type ", 5) && target) {
        for (const char *p = cmd + 5; *p; p++) {
            u8 ch = (u8)*p;
            post(target->owner, (Msg){.h = target->h, .m = 0x102, .w = ch, .l = 1});
        }
        next_at = now_ns_val + 150000000ULL;
    } else if (!strcmp(cmd, "enter") && target) {
        post(target->owner, (Msg){.h = target->h, .m = 0x100, .w = 0x0D, .l = 1});
        post(target->owner, (Msg){.h = target->h, .m = 0x102, .w = 0x0D, .l = 1});
        post(target->owner, (Msg){.h = target->h, .m = 0x101, .w = 0x0D, .l = 0xC0000001u});
        next_at = now_ns_val + 100000000ULL;
    } else if (!strcmp(cmd, "esc") && target) {
        post(target->owner, (Msg){.h = target->h, .m = 0x100, .w = 0x1B, .l = 1});
        post(target->owner, (Msg){.h = target->h, .m = 0x101, .w = 0x1B, .l = 0xC0000001u});
        next_at = now_ns_val + 150000000ULL;
    } else if (!strncmp(cmd, "ctrl ", 5) && target) {
        u8 ch = (u8)toupper((u8)cmd[5]);
        g_keys[0x11] = 0x80; g_keys[0xA2] = 0x80; ctrl_held = true;
        post(target->owner, (Msg){.h = target->h, .m = 0x100, .w = ch, .l = 1});
        post(target->owner, (Msg){.h = target->h, .m = 0x101, .w = ch, .l = 0xC0000001u});
        next_at = now_ns_val + 250000000ULL;
    } else if (!strncmp(cmd, "cmd ", 4) && target) {
        Wnd *top = target; while (top->parent) top = top->parent;
        post(top->owner, (Msg){.h = top->h, .m = 0x111, .w = (u64)atoi(cmd + 4), .l = 0});
        next_at = now_ns_val + 200000000ULL;
    } else if (!strncmp(cmd, "dlg ", 4)) {
        for (int i = MAXW - 1; i >= 0; i--) {
            Wnd *d = g_wnd[i];
            if (d && !d->dead && d->shown && !strcasecmp(d->cls, "#32770")) {
                for (int j = 0; j < MAXW; j++) {
                    Wnd *ch = g_wnd[j];
                    if (ch && !ch->dead && ch->parent == d && (ch->menu & 0xffff) == 1152) {
                        free(ch->text); ch->text = strdup(cmd + 4);
                        break;
                    }
                }
                post(d->owner, (Msg){.h = d->h, .m = 0x111, .w = 1, .l = 0});
                break;
            }
        }
        next_at = now_ns_val + 250000000ULL;
    } else if (!strcmp(cmd, "close")) {
        for (int i = MAXW - 1; i >= 0; i--) {
            Wnd *w = g_wnd[i];
            if (w && !w->dead && !w->parent && w->shown && !msg_only(w))
                post(w->owner, (Msg){.h = w->h, .m = 0x10, .w = 0, .l = 0});
        }
        next_at = now_ns_val + 200000000ULL;
    }
    (void)c;
}
static void dump_gui_tree(Wnd *w) {
    Menu *m = (!w->parent && w->menu) ? menu(w->menu) : NULL;
    fprintf(stderr, "[GUI] top hwnd=%llx cls=%s title=\"%s\" size=%dx%d menu=%llx\n",
            (unsigned long long)w->h, w->cls, w->text, g_shot_w, g_shot_h, (unsigned long long)w->menu);
    if (m) {
        fprintf(stderr, "  menu (%d):", m->n);
        for (int i = 0; i < m->n; i++) fprintf(stderr, " [%s]", m->it[i].t ? m->it[i].t : "-");
        fprintf(stderr, "\n");
    }
    for (int i = 0; i < MAXW; i++) {
        Wnd *ch = g_wnd[i];
        if (!ch || ch->dead || !ch->parent) continue;
        int ox = 0, oy = 0;
        if (top_of(ch, &ox, &oy) != w) continue;
        WndExt *ce = wext(ch);
        fprintf(stderr, "  child hwnd=%llx cls=%s vis=%d rect=(%d,%d %dx%d) id=%llu text=\"%.50s\"",
                (unsigned long long)ch->h, ch->cls, ch->shown, ox, oy, ch->w, ch->hgt,
                (unsigned long long)(ch->menu & 0xffff), ch->text ? ch->text : "");
        if (ce && ce->ctl && ce->ctl_kind == CK_SB) {
            SbState *sb = ce->ctl;
            fprintf(stderr, " SB(%d):", sb->nparts);
            for (int k = 0; k < sb->nparts; k++) fprintf(stderr, " [%s]", sb->texts[k] ? sb->texts[k] : "");
        } else if (ce && ce->ctl && ce->ctl_kind == CK_TB) {
            TbState *tb = ce->ctl;
            fprintf(stderr, " TB(%d btns, il=%d)", tb->n, tb->il ? tb->il->n : 0);
        } else if (ce && ce->ctl && ce->ctl_kind == CK_TAB) {
            TabState *tb = ce->ctl;
            fprintf(stderr, " TAB(%d):", tb->n);
            for (int k = 0; k < tb->n; k++) fprintf(stderr, " [%s]", tb->labels[k] ? tb->labels[k] : "");
        } else if (ce && ce->ctl && ce->ctl_kind == CK_TV) {
            TvState *tv = ce->ctl;
            fprintf(stderr, " TV(%d):", tv->n);
            for (int k = 0; k < tv->n && k < 10; k++) fprintf(stderr, " [%s]", tv->items[k].text ? tv->items[k].text : "");
        } else if (ce && ce->ctl && ce->ctl_kind == CK_LV) {
            LvState *lv = ce->ctl;
            fprintf(stderr, " LV(%d cols, %d rows):", lv->ncols, lv->nrows);
            for (int k = 0; k < lv->ncols; k++) fprintf(stderr, " <%s>", lv->cols[k].text ? lv->cols[k].text : "");
        }
        fprintf(stderr, "\n");
    }
}
