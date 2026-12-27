#define _WIN32_WINNT 0x0602
#include <stdio.h>
#include <string.h>
#include <windows.h>
#define CHECK(x)                                                                                                                 \
    do {                                                                                                                         \
        if (!(x)) {                                                                                                              \
            printf("overlapped line %d error %lu\n", __LINE__, GetLastError());                                                  \
            return 1;                                                                                                            \
        }                                                                                                                        \
    } while (0)
int main(void) {
    HANDLE h = CreateFileA("async.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    HANDLE port = CreateIoCompletionPort(h, NULL, 77, 0);
    OVERLAPPED ov = {.Offset = 16, .hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)}, *done;
    DWORD n;
    ULONG_PTR key;
    char b[5] = {0};
    CHECK(port && ov.hEvent);
    CHECK(WriteFile(h, "test", 4, NULL, &ov) || GetLastError() == ERROR_IO_PENDING);
    CHECK(GetQueuedCompletionStatus(port, &n, &key, &done, 3000) && key == 77 && done == &ov && n == 4);
    CHECK(WaitForSingleObject(ov.hEvent, 0) == 0);
    CHECK(ReadFile(h, b, 4, NULL, &ov) || GetLastError() == ERROR_IO_PENDING);
    CHECK(GetOverlappedResultEx(h, &ov, &n, 3000, FALSE) && n == 4 && !strcmp(b, "test"));
    CHECK(GetQueuedCompletionStatus(port, &n, &key, &done, 3000) && n == 4 && done == &ov);
    CloseHandle(h);
    CloseHandle(port);
    HANDLE r, w;
    CHECK(CreatePipe(&r, &w, NULL, 0));
    ov.Offset = 0;
    CHECK(!ReadFile(r, b, 4, NULL, &ov) && GetLastError() == ERROR_IO_PENDING);
    CHECK(!GetOverlappedResultEx(r, &ov, &n, 10, FALSE) && GetLastError() == WAIT_TIMEOUT);
    CHECK(CancelIoEx(r, &ov));
    CHECK(!GetOverlappedResult(r, &ov, &n, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED);
    CHECK(!ReadFile(r, b, 4, NULL, &ov) && GetLastError() == ERROR_IO_PENDING);
    CHECK(WriteFile(w, "pipe", 4, &n, NULL));
    CHECK(GetOverlappedResultEx(r, &ov, &n, 3000, FALSE) && n == 4 && !strcmp(b, "pipe"));
    CloseHandle(r);
    CloseHandle(w);
    CloseHandle(ov.hEvent);
    return 0;
}
