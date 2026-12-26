/* A component found through the registry, loaded by its full path, that asks the program for options over COM and calls it back.
 * One source: com.dll with -shared -DSERVER, and com.exe. Both need -lole32; com.exe needs -ladvapi32. */
#define COBJMACROS
#include <stdio.h>
#include <windows.h>
#include <objbase.h>

static const GUID iid_options = {0x6b1f0c52, 0x3d7e, 0x4a55, {0x91, 0x0a, 0x5e, 0x21, 0xc4, 0x77, 0x08, 0xd1}};
static const GUID iid_schemes = {0x6b1f0c53, 0x3d7e, 0x4a55, {0x91, 0x0a, 0x5e, 0x21, 0xc4, 0x77, 0x08, 0xd1}};

typedef struct Scheme Scheme;
typedef struct { HRESULT(WINAPI *QueryInterface)(Scheme *, REFIID, void **); ULONG(WINAPI *AddRef)(Scheme *); ULONG(WINAPI *Release)(Scheme *);
    HRESULT(WINAPI *get_Name)(Scheme *, LPWSTR *); HRESULT(WINAPI *get_Secure)(Scheme *, BOOL *); HRESULT(WINAPI *GetOrigins)(Scheme *, UINT32 *, LPWSTR **); } SchemeVtbl;
struct Scheme { const SchemeVtbl *v; LONG refs; };
typedef struct Options Options; /* the interface with the version, and a second one of the same object with the schemes */
typedef struct { HRESULT(WINAPI *QueryInterface)(Options *, REFIID, void **); ULONG(WINAPI *AddRef)(Options *); ULONG(WINAPI *Release)(Options *);
    HRESULT(WINAPI *get_Version)(Options *, LPWSTR *); } OptionsVtbl;
struct Options { const OptionsVtbl *v; };
typedef struct Schemes Schemes;
typedef struct { HRESULT(WINAPI *QueryInterface)(Schemes *, REFIID, void **); ULONG(WINAPI *AddRef)(Schemes *); ULONG(WINAPI *Release)(Schemes *);
    HRESULT(WINAPI *GetSchemes)(Schemes *, UINT32 *, Scheme ***); } SchemesVtbl;
struct Schemes { const SchemesVtbl *v; };
typedef struct Handler Handler;
typedef struct { HRESULT(WINAPI *QueryInterface)(Handler *, REFIID, void **); ULONG(WINAPI *AddRef)(Handler *); ULONG(WINAPI *Release)(Handler *);
    HRESULT(WINAPI *Invoke)(Handler *, HRESULT, LPCWSTR); } HandlerVtbl;
struct Handler { const HandlerVtbl *v; LONG refs; };
typedef HRESULT(WINAPI *CreateFn)(BOOL, int, LPCWSTR, IUnknown *, Handler *);

#ifdef SERVER
static const GUID iid_other = {0x6b1f0c54, 0x3d7e, 0x4a55, {0x91, 0x0a, 0x5e, 0x21, 0xc4, 0x77, 0x08, 0xd1}};
/* Reports to the handler what it read from the options; a missing part ends the call with its own error. */
__declspec(dllexport) HRESULT WINAPI CreateFromOptions(BOOL check, int kind, LPCWSTR folder, IUnknown *options, Handler *handler) {
    Options *o = NULL; Schemes *s = NULL; void *none = &none; Scheme **list = NULL; LPWSTR version = NULL, name = NULL, *origins = NULL;
    UINT32 n = 0, on = 0; BOOL secure = FALSE; WCHAR text[300];
    if (IUnknown_QueryInterface(options, &iid_other, &none) != E_NOINTERFACE || none) return MAKE_HRESULT(1, FACILITY_ITF, 0x201);
    if (FAILED(IUnknown_QueryInterface(options, &iid_options, (void **)&o)) || FAILED(o->v->get_Version(o, &version))) return MAKE_HRESULT(1, FACILITY_ITF, 0x202);
    if (FAILED(IUnknown_QueryInterface(options, &iid_schemes, (void **)&s)) || FAILED(s->v->GetSchemes(s, &n, &list)) || n != 2) return MAKE_HRESULT(1, FACILITY_ITF, 0x203);
    wsprintfW(text, L"%d %d %s %s", check, kind, folder, version);
    CoTaskMemFree(version);
    for (UINT32 i = 0; i < n; i++) {
        if (FAILED(list[i]->v->get_Name(list[i], &name)) || FAILED(list[i]->v->get_Secure(list[i], &secure)) || FAILED(list[i]->v->GetOrigins(list[i], &on, &origins)) || on != 1) return MAKE_HRESULT(1, FACILITY_ITF, 0x204);
        wsprintfW(text + lstrlenW(text), L" | %s %d %s", name, secure, origins[0]);
        CoTaskMemFree(name); CoTaskMemFree(origins[0]); CoTaskMemFree(origins);
        list[i]->v->Release(list[i]);
    }
    CoTaskMemFree(list);
    o->v->Release(o); s->v->Release(s);
    handler->v->AddRef(handler);
    HRESULT r = handler->v->Invoke(handler, E_ABORT, text);
    handler->v->Release(handler);
    return r;
}
#else
static const GUID iid_unknown = {0, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
static LONG option_refs = 1;
static WCHAR got[300];
static HRESULT got_code;
static LPWSTR text(LPCWSTR s) { LPWSTR t = CoTaskMemAlloc((lstrlenW(s) + 1) * sizeof *t); return t ? lstrcpyW(t, s) : NULL; }

static HRESULT WINAPI scheme_qi(Scheme *t, REFIID id, void **out) { *out = IsEqualGUID(id, &iid_unknown) ? t : NULL; if (!*out) return E_NOINTERFACE; InterlockedIncrement(&t->refs); return S_OK; }
static ULONG WINAPI scheme_add(Scheme *t) { return InterlockedIncrement(&t->refs); }
static ULONG WINAPI scheme_release(Scheme *t) { return InterlockedDecrement(&t->refs); }
static Scheme schemes[2];
static HRESULT WINAPI scheme_name(Scheme *t, LPWSTR *out) { *out = text(t == schemes ? L"tauri" : L"caf\u00e9"); return S_OK; }
static HRESULT WINAPI scheme_secure(Scheme *t, BOOL *out) { *out = t == schemes; return S_OK; }
static HRESULT WINAPI scheme_origins(Scheme *t, UINT32 *n, LPWSTR **out) { *n = 1; *out = CoTaskMemAlloc(sizeof **out); **out = text(t == schemes ? L"tauri://localhost" : L"*"); return S_OK; }
static const SchemeVtbl scheme_v = {scheme_qi, scheme_add, scheme_release, scheme_name, scheme_secure, scheme_origins};

static Options options;
static Schemes options2;
static HRESULT options_find(REFIID id, void **out) {
    *out = IsEqualGUID(id, &iid_unknown) || IsEqualGUID(id, &iid_options) ? (void *)&options : IsEqualGUID(id, &iid_schemes) ? (void *)&options2 : NULL;
    if (!*out) return E_NOINTERFACE;
    InterlockedIncrement(&option_refs);
    return S_OK;
}
static HRESULT WINAPI options_qi(Options *t, REFIID id, void **out) { (void)t; return options_find(id, out); }
static ULONG WINAPI options_add(Options *t) { (void)t; return InterlockedIncrement(&option_refs); }
static ULONG WINAPI options_release(Options *t) { (void)t; return InterlockedDecrement(&option_refs); }
static HRESULT WINAPI options_version(Options *t, LPWSTR *out) { (void)t; *out = text(L"110.0.1587.40"); return S_OK; }
static HRESULT WINAPI options2_qi(Schemes *t, REFIID id, void **out) { (void)t; return options_find(id, out); }
static ULONG WINAPI options2_add(Schemes *t) { (void)t; return InterlockedIncrement(&option_refs); }
static ULONG WINAPI options2_release(Schemes *t) { (void)t; return InterlockedDecrement(&option_refs); }
static HRESULT WINAPI options2_schemes(Schemes *t, UINT32 *n, Scheme ***out) {
    (void)t;
    *out = CoTaskMemAlloc(2 * sizeof **out);
    for (int i = 0; i < 2; i++) { (*out)[i] = &schemes[i]; scheme_add(&schemes[i]); }
    *n = 2;
    return S_OK;
}
static const OptionsVtbl options_v = {options_qi, options_add, options_release, options_version};
static const SchemesVtbl options2_v = {options2_qi, options2_add, options2_release, options2_schemes};

static HRESULT WINAPI handler_qi(Handler *t, REFIID id, void **out) { *out = IsEqualGUID(id, &iid_unknown) ? t : NULL; if (!*out) return E_NOINTERFACE; InterlockedIncrement(&t->refs); return S_OK; }
static ULONG WINAPI handler_add(Handler *t) { return InterlockedIncrement(&t->refs); }
static ULONG WINAPI handler_release(Handler *t) { return InterlockedDecrement(&t->refs); }
static HRESULT WINAPI handler_invoke(Handler *t, HRESULT code, LPCWSTR s) { (void)t; got_code = code; lstrcpynW(got, s, ARRAYSIZE(got)); return S_FALSE; }
static const HandlerVtbl handler_v = {handler_qi, handler_add, handler_release, handler_invoke};

#define KEY L"Software\\PicoSoftTest\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
#define DIR L"C:\\PicoSoftTest"
static LSTATUS location(REGSAM view, WCHAR *out, DWORD bytes) { /* as programs look for a runtime: open, read, end the text themselves */
    HKEY k;
    DWORD type = 0;
    LSTATUS r = RegOpenKeyExW(HKEY_CURRENT_USER, KEY, 0, KEY_READ | view, &k);
    if (r) return r;
    r = RegQueryValueExW(k, L"Location", NULL, &type, (BYTE *)out, &bytes);
    RegCloseKey(k);
    if (!r && type != REG_SZ) return ERROR_INVALID_DATA;
    if (!r) out[bytes / sizeof *out] = 0;
    return r;
}
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (error %lu)\n", __LINE__, #x, GetLastError()); bad = 1; goto done; } } while (0)
int main(void) {
    int bad = 0;
    HKEY k = NULL;
    HMODULE m = NULL;
    WCHAR here[MAX_PATH], at[MAX_PATH], path[MAX_PATH + 40];
    Handler handler = {&handler_v, 1};
    options.v = &options_v; options2.v = &options2_v;
    schemes[0] = schemes[1] = (Scheme){&scheme_v, 1};
    CHECK(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)));
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\PicoSoftTest");
    CHECK(location(KEY_WOW64_32KEY, at, sizeof at - 2) == ERROR_FILE_NOT_FOUND);

    CHECK(GetModuleFileNameW(NULL, here, MAX_PATH));
    *wcsrchr(here, L'\\') = 0;
    wsprintfW(path, L"%s\\com.dll", here);
    CreateDirectoryW(DIR, NULL); CreateDirectoryW(DIR L"\\125.0.0.1", NULL);
    CHECK(CopyFileW(path, DIR L"\\125.0.0.1\\Component.dll", FALSE));
    CHECK(!RegCreateKeyExW(HKEY_CURRENT_USER, KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL));
    CHECK(!RegSetValueExW(k, L"Location", 0, REG_SZ, (const BYTE *)DIR L"\\125.0.0.1", sizeof DIR L"\\125.0.0.1"));

    CHECK(!location(KEY_WOW64_32KEY, at, sizeof at - 2) && !lstrcmpW(at, DIR L"\\125.0.0.1"));
    CHECK(!location(KEY_WOW64_64KEY, at, sizeof at - 2) && !lstrcmpW(at, DIR L"\\125.0.0.1"));
    CHECK(location(0, at, 4) == ERROR_MORE_DATA);
    wsprintfW(path, L"%s\\Missing.dll", at);
    CHECK(!LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) && GetLastError() == ERROR_MOD_NOT_FOUND);
    CHECK(!location(0, at, sizeof at - 2));
    wsprintfW(path, L"%s\\Component.dll", at);
    CHECK(m = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH));
    CHECK(GetModuleFileNameW(m, here, MAX_PATH) && !lstrcmpiW(here, path));
    CHECK(!GetProcAddress(m, "NotThere") && GetLastError() == ERROR_PROC_NOT_FOUND);
    CreateFn create = (CreateFn)(void (*)(void))GetProcAddress(m, "CreateFromOptions");
    CHECK(create);

    CHECK(create(TRUE, 0, L"C:\\data", (IUnknown *)&options, &handler) == S_FALSE);
    CHECK(got_code == E_ABORT);
    CHECK(!lstrcmpW(got, L"1 0 C:\\data 110.0.1587.40 | tauri 1 tauri://localhost | caf\u00e9 0 *"));
    CHECK(handler.refs == 1 && option_refs == 1 && schemes[0].refs == 1 && schemes[1].refs == 1);
done:
    if (m) FreeLibrary(m);
    if (k) RegCloseKey(k);
    if (RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\PicoSoftTest") && !bad) { puts("the key is still there"); bad = 1; }
    if (!bad && location(0, at, sizeof at - 2) != ERROR_FILE_NOT_FOUND) { puts("the value is still there"); bad = 1; }
    DeleteFileW(DIR L"\\125.0.0.1\\Component.dll"); RemoveDirectoryW(DIR L"\\125.0.0.1"); RemoveDirectoryW(DIR);
    CoUninitialize();
    if (!bad) puts("all checks passed");
    return bad;
}
#endif
