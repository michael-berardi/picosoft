/* Folders and files by their handles: listing, removing, renaming, and links that are not followed. */
#include <windows.h>
#include <winternl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(e) do { if (!(e)) { printf("FAIL %s:%d %s (error %lu)\n", __FILE__, __LINE__, #e, GetLastError()); failed++; } } while (0)
#define ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static HANDLE look(const wchar_t *p, DWORD access) { return CreateFileW(p, access, ALL, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL); }
static void put(const wchar_t *p, const char *s) {
    DWORD n;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE && WriteFile(h, s, (DWORD)strlen(s), &n, NULL));
    CloseHandle(h);
}
static BOOL there(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static BOOL dispose(HANDLE h, DWORD flags) { return SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)21, &flags, sizeof flags); }

/* Lists with one class of information; the sum of what was seen, each name once. */
static int list(HANDLE h, int restart, int next, size_t name_at, DWORD room, int *folders) {
    static BYTE page[4096] __attribute__((aligned(8)));
    int seen = 0, cls = restart;
    *folders = 0;
    while (GetFileInformationByHandleEx(h, (FILE_INFO_BY_HANDLE_CLASS)cls, page, room)) {
        for (BYTE *p = page;; p += *(DWORD *)p) {
            FILE_ID_BOTH_DIR_INFO *f = (void *)p; /* all classes begin alike */
            wchar_t *n = (wchar_t *)(p + name_at);
            CHECK(((ULONG_PTR)p & 7) == 0 && p + name_at + f->FileNameLength <= page + room);
            if (f->FileNameLength >= 8 && !memcmp(n, L"name", 8)) { seen++; CHECK(f->EndOfFile.QuadPart == 3 && f->LastWriteTime.QuadPart); }
            if (f->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) ++*folders;
            if (!f->NextEntryOffset) break;
        }
        cls = next;
    }
    CHECK(GetLastError() == ERROR_NO_MORE_FILES);
    return seen;
}
static void listing(void) {
    BYTE small[106] __attribute__((aligned(8)));
    wchar_t p[64];
    int folders;
    CHECK(CreateDirectoryW(L"fs_list", NULL) && CreateDirectoryW(L"fs_list\\in", NULL));
    for (int i = 0; i < 100; i++) { swprintf(p, 64, L"fs_list\\name \u00e4 %d", i); put(p, "abc"); }
    HANDLE h = look(L"fs_list", FILE_LIST_DIRECTORY | DELETE | SYNCHRONIZE);
    CHECK(h != INVALID_HANDLE_VALUE);
    CHECK(list(h, 11, 10, offsetof(FILE_ID_BOTH_DIR_INFO, FileName), 512, &folders) == 100 && folders == 3); /* with . and .. */
    CHECK(list(h, 15, 14, 68, 4096, &folders) == 100 && folders == 3);
    CHECK(list(h, 20, 19, 88, 1000, &folders) == 100 && folders == 3);
    CHECK(!GetFileInformationByHandleEx(h, FileIdBothDirectoryInfo, small, 8) && GetLastError() == ERROR_BAD_LENGTH);
    CHECK(GetFileInformationByHandleEx(h, FileIdBothDirectoryRestartInfo, small, sizeof small));
    CHECK(!dispose(h, 3) && GetLastError() == ERROR_DIR_NOT_EMPTY && there(L"fs_list"));
    /* Removing while listing leaves nothing out. */
    static BYTE page[1024] __attribute__((aligned(8)));
    int cls = FileIdBothDirectoryRestartInfo, gone = 0;
    while (GetFileInformationByHandleEx(h, cls, page, sizeof page)) {
        for (FILE_ID_BOTH_DIR_INFO *f = (void *)page;; f = (void *)((BYTE *)f + f->NextEntryOffset)) {
            if (f->FileName[0] != '.') {
                swprintf(p, 64, L"fs_list\\%.*ls", (int)(f->FileNameLength / 2), f->FileName);
                HANDLE one = look(p, DELETE);
                CHECK(one != INVALID_HANDLE_VALUE && dispose(one, 3));
                CloseHandle(one);
                CHECK(!there(p));
                gone++;
            }
            if (!f->NextEntryOffset) break;
        }
        cls = FileIdBothDirectoryInfo;
    }
    CHECK(gone == 101);
    CHECK(dispose(h, 3));
    CloseHandle(h);
    CHECK(!there(L"fs_list"));
    put(L"fs_file", "abc");
    h = look(L"fs_file", GENERIC_READ);
    CHECK(!GetFileInformationByHandleEx(h, FileIdBothDirectoryInfo, page, sizeof page) && GetLastError() == ERROR_INVALID_PARAMETER);
    CloseHandle(h);
    WIN32_FIND_DATAW d;
    CHECK(FindFirstFileW(L"fs_file\\*", &d) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_DIRECTORY);
    CHECK(FindFirstFileW(L"fs_file\\x\\*", &d) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND);
    CHECK(DeleteFileW(L"fs_file"));
}
static void removing(void) {
    FILE_DISPOSITION_INFO yes = {TRUE}, no = {FALSE};
    put(L"fs_a", "a");
    HANDLE h = look(L"fs_a", DELETE);
    CHECK(SetFileInformationByHandle(h, FileDispositionInfo, &yes, sizeof yes) && SetFileInformationByHandle(h, FileDispositionInfo, &no, sizeof no));
    CloseHandle(h);
    CHECK(there(L"fs_a"));
    CHECK(SetFileAttributesW(L"fs_a", FILE_ATTRIBUTE_READONLY));
    h = look(L"fs_a", DELETE);
    CHECK(!SetFileInformationByHandle(h, FileDispositionInfo, &yes, sizeof yes) && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(!dispose(h, 3) && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(dispose(h, 3 | 0x10)); /* also what may only be read */
    CloseHandle(h);
    CHECK(!there(L"fs_a"));
    /* It is the open file that goes, not another one that has its name by now. */
    put(L"fs_a", "a");
    h = look(L"fs_a", DELETE);
    CHECK(MoveFileExW(L"fs_a", L"fs_b", 0));
    put(L"fs_a", "new");
    CHECK(dispose(h, 3));
    CloseHandle(h);
    CHECK(there(L"fs_a") && !there(L"fs_b"));
    CHECK(DeleteFileW(L"fs_a"));
}
static void links(void) {
    FILE_ATTRIBUTE_TAG_INFO tag;
    int folders;
    CHECK(CreateDirectoryW(L"fs_kept", NULL) && CreateDirectoryW(L"fs_links", NULL));
    put(L"fs_kept\\f", "kept");
    CHECK(CreateSymbolicLinkW(L"fs_links\\file", L"..\\fs_kept\\f", 0) && CreateSymbolicLinkW(L"fs_links\\dir", L"..\\fs_kept", SYMBOLIC_LINK_FLAG_DIRECTORY));
    HANDLE h = look(L"fs_links", FILE_LIST_DIRECTORY);
    list(h, 11, 10, offsetof(FILE_ID_BOTH_DIR_INFO, FileName), 4096, &folders);
    CHECK(folders == 3); /* ., .. and the link to a folder */
    CloseHandle(h);
    const wchar_t *names[] = {L"fs_links\\file", L"fs_links\\dir"};
    for (int i = 0; i < 2; i++) {
        h = look(names[i], DELETE | FILE_READ_ATTRIBUTES);
        CHECK(h != INVALID_HANDLE_VALUE && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof tag));
        CHECK(tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && tag.ReparseTag == IO_REPARSE_TAG_SYMLINK);
        CHECK(dispose(h, 3));
        CloseHandle(h);
        CHECK(!there(names[i]) && there(L"fs_kept\\f")); /* the link goes, what it points to stays */
    }
    CHECK(RemoveDirectoryW(L"fs_links") && DeleteFileW(L"fs_kept\\f") && RemoveDirectoryW(L"fs_kept"));
}
static BOOL rename_to(HANDLE h, int cls, DWORD flags, HANDLE root, const wchar_t *to) {
    union { FILE_RENAME_INFO i; BYTE b[256]; } r;
    memset(&r, 0, sizeof r);
    memcpy(&r, &flags, 4);
    r.i.RootDirectory = root;
    r.i.FileNameLength = (DWORD)(wcslen(to) * 2);
    memcpy(r.i.FileName, to, r.i.FileNameLength);
    return SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)cls, &r, (DWORD)(offsetof(FILE_RENAME_INFO, FileName) + r.i.FileNameLength + 2));
}
static void renaming(void) {
    wchar_t p[MAX_PATH];
    put(L"fs_x", "x");
    put(L"fs_y", "yy");
    HANDLE h = look(L"fs_x", DELETE | GENERIC_READ);
    CHECK(!rename_to(h, FileRenameInfo, FALSE, NULL, L"fs_y") && GetLastError() == ERROR_ALREADY_EXISTS);
    CHECK(rename_to(h, 22, 3, NULL, L"fs_y") && !there(L"fs_x"));
    CHECK(rename_to(h, FileRenameInfo, FALSE, NULL, L"fs_z") && !there(L"fs_y") && there(L"fs_z"));
    CHECK(GetFinalPathNameByHandleW(h, p, MAX_PATH, 0) && !wcscmp(p + wcslen(p) - 5, L"\\fs_z"));
    CHECK(GetFileSize(h, NULL) == 1);
    CHECK(dispose(h, 3)); /* under its new name */
    CloseHandle(h);
    CHECK(!there(L"fs_z"));
}
int main(void) {
    listing(); removing(); links(); renaming();
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
