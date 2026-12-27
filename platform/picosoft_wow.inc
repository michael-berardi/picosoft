/* PE32 import ABI. p = translated pointer, i = integer, h = handle. Only
 * explicitly marshalled calls may reach the Win64 implementation. */
typedef struct {
    const char *name, *args;
    bool cdecl;
} Import32;
#define S(n, a) {#n, a, false}
#define C(n, a) {#n, a, true}
#define W32(n, a) S(n##A, a), S(n##W, a)
static const Import32 imports32[] = {C(_ismbblead,"i"), C(_lock,"i"), C(_unlock,"i"), C(strchr,"pi"), S(IsDBCSLeadByteEx,"ii"), S(MultiByteToWideChar,"iipipi"), S(WideCharToMultiByte,"iipipipp"), S(IsDBCSLeadByte, "i"),
                                     S(GetLastError, ""),
                                     S(SetLastError, "i"),
                                     S(ExitProcess, "i"),
                                     S(Sleep, "i"),
                                     S(GetTickCount, ""),
                                     S(GetCurrentProcessId, ""),
                                     S(GetCurrentThreadId, ""),
                                     S(GetCurrentProcess, ""),
                                     S(TlsGetValue, "i"),
                                     S(TlsSetValue, "ii"),
                                     S(TlsAlloc, ""),
                                     S(TlsFree, "i"),
                                     S(IsWow64Process, "hp"),
                                     S(IsProcessorFeaturePresent, "i"),
                                     S(SetUnhandledExceptionFilter, "i"),
                                     S(AddVectoredExceptionHandler, "ii"),
                                     S(RemoveVectoredExceptionHandler, "i"),
                                     S(UnhandledExceptionFilter, "p"),
                                     S(GetStdHandle, "i"),
                                     S(CloseHandle, "h"),
                                     S(ReadFile, "hpipp"),
                                     S(WriteFile, "hpipp"),
                                     S(SetFilePointer, "hipi"),
                                     S(GetFileSize, "hp"),
                                     S(FlushFileBuffers, "h"),
                                     W32(CreateFile, "piipiii"),
                                     W32(DeleteFile, "p"),
                                     W32(GetFileAttributes, "p"),
                                     W32(GetModuleHandle, "p"),
                                     W32(GetModuleFileName, "ppi"),
                                     W32(LoadLibrary, "p"),
                                     S(FreeLibrary, "p"),
                                     W32(GetSystemDirectory, "pi"),
                                     W32(GetWindowsDirectory, "pi"),
                                     W32(GetSystemWow64Directory, "pi"),
                                     W32(GetTempPath, "ip"),
                                     W32(MessageBox, "ippi"),
                                     W32(RegCreateKeyEx, "hpipiippp"),
                                     W32(RegOpenKeyEx, "hpiip"),
                                     W32(RegSetValueEx, "hpiipi"),
                                     W32(RegQueryValueEx, "hppppp"),
                                     S(RegCloseKey, "h"),
                                     S(RegFlushKey, "h"),
                                     S(VirtualProtect, "piip"),
                                     S(QueryPerformanceCounter, "p"),
                                     S(QueryPerformanceFrequency, "p"),
                                     S(GetProcessHeap, ""),
                                     C(exit, "i"),
                                     C(_exit, "i"),
                                     C(_cexit, ""),
                                     C(abort, ""),
                                     C(_crt_atexit, "i"),
                                     C(atexit, "i"),
                                     C(_onexit, "i"),
                                     C(signal, "ii"),
                                     C(_amsg_exit, "i"),
                                     C(_fpreset, ""),
                                     C(_initialize_narrow_environment, ""),
                                     C(_initialize_wide_environment, ""),
                                     C(_configure_narrow_argv, "i"),
                                     C(_configure_wide_argv, "i"),
                                     C(_set_new_mode, "i"),
                                     C(_set_app_type, "i"),
                                     C(__set_app_type, "i"),
                                     C(_configthreadlocale, "i"),
                                     C(__setusermatherr, "i"),
                                     C(_set_invalid_parameter_handler, "i"),
                                     C(_controlfp, "ii"),
                                     C(_controlfp_s, "pii"),
                                     C(memcpy, "ppi"),
                                     C(memmove, "ppi"),
                                     C(memset, "pii"),
                                     C(memcmp, "ppi"),
                                     C(strlen, "p"),
                                     C(strcpy, "pp"),
                                     C(strcmp, "pp"),
                                     C(strncmp, "ppi"),
                                     C(strcat, "pp"),
                                     C(wcslen, "p"),
                                     C(wcscmp, "pp"),
                                     C(atoi, "p"),
                                     C(puts, "p"),
                                     C(putchar, "i")};
#undef S
#undef C
#undef W32
static u32 *crt32;
static const char *const crt_names32[] = {"__argc", "__argv",   "__wargv", "_environ", "_wenviron",
                                          "_fmode", "_commode", "_acmdln", "_wcmdln"};
static u32 dup32(const void *s, bool wide) {
    size_t n = wide ? (len16(s) + 1) * 2 : strlen(s) + 1;
    return (u32)(u64)memcpy(need(ps_alloc32(n)), s, n);
}
static u64 data32(const char *name) {
    if (!crt32)
        crt32 = need(ps_alloc32(160));
    for (size_t i = 0; i < sizeof crt_names32 / sizeof *crt_names32; i++)
        if (!strcmp(name, crt_names32[i]))
            return (u64)(crt32 + i);
    if (!strcmp(name,"__initenv")) return (u64)(crt32+3);
    if (!strcmp(name,"__mb_cur_max")) {crt32[9]=1;return (u64)(crt32+9);}
    if (!strcmp(name, "_iob"))
        return (u64)(crt32 + 16);
    return 0;
}
static void init32(void) {
    env_blocks();
    data32("");
    crt32[0] = g_argc;
    for (int i = 1; i <= 4; i++) {
        int n = i <= 2 ? g_argc : g_envn;
        u32 *a = need(ps_alloc32((n + 1) * 4));
        for (int j = 0; j < n; j++) {
            const void *s = i == 1   ? (void *)g_argv[j]
                            : i == 2 ? (void *)g_wargv[j]
                            : i == 3 ? (void *)g_cenv[j]
                                     : (void *)g_wenv[j];
            a[j] = dup32(s, !(i & 1));
        }
        crt32[i] = (u32)(u64)a;
    }
    crt32[7] = dup32(g_cmd, false);
    crt32[8] = dup32(g_cmdw, true);
}
static GFile *file32(u32 v) {
    u32 off = v - (u32)(u64)(crt32 + 16);
    if (off >= 96)
        ps_fatal(1, "unsupported PE32 stream");
    return g_files + off / 32;
}
u64 ps_api32(Cpu *c, const char *name, ApiFn fn, u32 *pop) {
    u32 *a = (void *)ptr32(c->r[RSP] + 4);
#define IS(n) (!strcmp(name, #n))
#define PTR(i) ((void *)ptr32(a[i]))
    if (!strncmp(name, "__p_", 4) && data32(name + 4))
        return data32(name + 4);
    if (IS(_errno)) return (u64)(crt32+10);
    if (IS(fputc)) return f_write(file32(a[1]),(u8 *)a,1)==1?(u8)a[0]:~0u;
    if (IS(fwrite)) return a[1]?f_write(file32(a[3]),PTR(0),(u64)a[1]*a[2])/a[1]:0;
    if (IS(vfprintf)) return f_print(c,file32(a[0]),ptr32(a[1]),false,PTR(2),true);
    if (IS(GetCommandLineA) || IS(GetCommandLineW))
        return crt32[7 + IS(GetCommandLineW)];
    if (IS(__getmainargs) || IS(__wgetmainargs)) {
        *(u32 *)PTR(0) = crt32[0];
        *(u32 *)PTR(1) = crt32[1 + IS(__wgetmainargs)];
        *(u32 *)PTR(2) = crt32[3 + IS(__wgetmainargs)];
        return 0;
    }
    if (IS(_initterm) || IS(_initterm_e)) {
        for (u32 *p = PTR(0), *end = PTR(1); p < end; p++)
            if (*p) {
                u32 v = PS_CALL(c, *p, 0);
                if (v && IS(_initterm_e))
                    return v;
            }
        return 0;
    }
    if (IS(malloc) || IS(calloc))
        return (u64)ps_alloc32((u64)a[0] * (IS(calloc) ? a[1] : 1));
    if (IS(free)) {
        ps_free32(PTR(0));
        return 0;
    }
    if (IS(HeapAlloc) || IS(HeapFree)) {
        *pop = 12;
        if (IS(HeapAlloc))
            return (u64)ps_alloc32(a[2]);
        ps_free32(PTR(2));
        return 1;
    }
    if (IS(__acrt_iob_func) || IS(__iob_func))
        return (u64)(crt32 + 16) + (IS(__acrt_iob_func) ? 32 * a[0] : 0);
    if (IS(setvbuf)) {
        GFile *f = file32(a[0]);
        pthread_mutex_lock(&f->m);
        f_flush(f);
        f->mode = a[2] == 4 ? 2 : 0;
        pthread_mutex_unlock(&f->m);
        return 0;
    }
    if (IS(fflush))
        return a[0] ? f_flush(file32(a[0])) : (flush_all(), 0);
    if (IS(printf))
        return f_print(c, &g_files[1], ptr32(a[0]), false, (void *)(a + 1), true);
    if (IS(fprintf))
        return f_print(c, file32(a[0]), ptr32(a[1]), false, (void *)(a + 2), true);
    if (IS(__stdio_common_vfprintf))
        return f_print(c, file32(a[2]), ptr32(a[3]), false, PTR(5), false);
    if (IS(__stdio_common_vsprintf))
        return s_print(c, ptr32(a[2]), a[3], ptr32(a[4]), false, PTR(6), a[0] & 1 ? 1 : a[0] & 2 ? 0 : 2, ~0ull, false);
    if (IS(GetProcAddress)) {
        *pop = 8;
        Module *m = mod_of(ptr32(a[0]));
        if (!m)
            return fail(c, E_MOD);
        return ps_proc(m, a[1] < 65536 ? NULL : PTR(1), a[1]);
    }
    if (IS(RaiseException)) {
        c->rip = *(a - 1);
        c->r[RSP] += 20;
        ps_except32(c, a[0], a[1], a[2], PTR(3));
    }
    if (IS(InitializeCriticalSection) || IS(DeleteCriticalSection) || IS(EnterCriticalSection) || IS(LeaveCriticalSection)) {
        u32 *s = PTR(0);
        *pop = 4;
        if (IS(EnterCriticalSection)) {
            if (ALOAD(s + 3) != tid(c)) {
                lock32(s + 4);
                __atomic_store_n(s + 3, tid(c), __ATOMIC_SEQ_CST);
            }
            s[2]++;
        } else if (IS(LeaveCriticalSection)) {
            if (!--s[2]) {
                __atomic_store_n(s + 3, 0, __ATOMIC_SEQ_CST);
                unlock32(s + 4);
            }
        } else
            memset(s, 0, 24);
        return 0;
    }
    if (IS(GetStartupInfoA) || IS(GetStartupInfoW)) {
        *pop = 4;
        u32 *s = PTR(0);
        memset(s, 0, 68);
        s[0] = 68;
        s[11] = 0x100;
        for (int i = 0; i < 3; i++)
            s[14 + i] = (u32)g_std[i];
        return 0;
    }
    if (IS(VirtualQuery)) {
        *pop = 12;
        Module *m = ps_module_at(ptr32(a[0]));
        if (!m || a[2] < 28)
            return 0;
        u32 q[7] = {a[0] & ~4095u, (u32)(u64)m->base, 0x80, (u32)m->size, 0x1000, 0x40, 0x1000000};
        memcpy(PTR(1), q, sizeof q);
        return sizeof q;
    }
    if ((IS(ReadFile) || IS(WriteFile)) && a[4]) {
        *pop = 20;
        return fail(c, E_UNSUP);
    }
    for (size_t i = 0; i < sizeof imports32 / sizeof *imports32; i++) {
        const Import32 *imp = imports32 + i;
        if (strcmp(name, imp->name))
            continue;
        u64 args[16] = {0}, *save = c->args32;
        for (int j = 0; imp->args[j]; j++)
            args[j] = imp->args[j] == 'p' ? ptr32(a[j]) : imp->args[j] == 'h' && a[j] >= 0xfffffffe ? (u64)(i64)(i32)a[j] : a[j];
        if (!imp->cdecl)
            *pop = 4 * strlen(imp->args);
        c->args32 = args;
        u64 result = fn(c);
        c->args32 = save;
        return result;
    }
    ps_fatal(0xc0000139, "no PE32 thunk for %s", name);
#undef IS
#undef PTR
}
