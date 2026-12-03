#ifndef NOTE_TIME_FIXTURE_H
#define NOTE_TIME_FIXTURE_H

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/time.h>
#endif

/* Set atime/mtime on an existing regular file in the test's private directory. */
static void note_time_fixture_set(const char *root, const char *name, int64_t ms) {
    char *path = malloc(strlen(root) + strlen(name) + 2);
    assert(path);
    sprintf(path, "%s/%s", root, name);
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    assert(n > 0);
    wchar_t *wide_path = malloc((size_t)n * sizeof(*wide_path));
    assert(wide_path && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide_path, n));
    HANDLE file = CreateFileW(wide_path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    assert(file != INVALID_HANDLE_VALUE);
    SYSTEMTIME unix_epoch = {.wYear = 1970, .wMonth = 1, .wDay = 1};
    FILETIME origin;
    assert(SystemTimeToFileTime(&unix_epoch, &origin));
    uint64_t ticks = ((uint64_t)origin.dwHighDateTime << 32) | origin.dwLowDateTime;
    ticks += (uint64_t)ms * 10000;
    FILETIME time = {(DWORD)ticks, (DWORD)(ticks >> 32)};
    assert(SetFileTime(file, NULL, &time, &time) && CloseHandle(file));
    free(wide_path);
#else
    long fraction = (long)(ms % 1000);
    struct timeval time = {.tv_sec = ms / 1000, .tv_usec = fraction * 1000};
    if (fraction < 0) { --time.tv_sec; time.tv_usec += 1000000; }
    const struct timeval times[] = {time,time};
    assert(utimes(path,times) == 0);
#endif
    free(path);
}
#endif
