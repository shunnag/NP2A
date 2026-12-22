/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef uint64_t UINT64;
typedef uint32_t UINT32, FILE_INFORMATION_CLASS;
typedef uint16_t WCHAR;
typedef int8_t SINT8;
#define ZeroMemory(p, n) memset((p), 0, (n))
#define TRACEOUTW(expr) ((void)0)
#include "record.h"
_Static_assert(NP2_DIR_BYTES == 616, "Win32 stride");
_Static_assert(offsetof(NP2_FILE_BOTH_DIR_INFORMATION, FileName) == 94, "NT name offset");
enum {
    NP2_STATUS_SUCCESS, NP2_STATUS_OBJECT_NAME_NOT_FOUND, NP2_STATUS_NO_MORE_FILES,
    NP2_STATUS_BUFFER_TOO_SMALL, NP2_STATUS_INVALID_DEVICE_REQUEST,
    NP2_SL_RETURN_SINGLE_ENTRY, FileBothDirectoryInformation
};

typedef struct { void *hFindFile; unsigned cursor; } Search;
typedef struct {
    UINT32 statusAddr, outBufferAddr;
    struct {
        unsigned flags;
        struct {
            struct { UINT32 length; } read;
            struct { FILE_INFORMATION_CLASS FileInformationClass; } queryDirectory;
        } parameters;
    } stack;
} Request;

static unsigned char guest[8 + 3 * 616 + 8];
static void hostdrvNT_memwrite(UINT32 addr, const void *p, unsigned size)
{
    assert(addr <= sizeof guest && size <= sizeof guest - addr);
    memcpy(guest + addr, p, size);
}
static void cpu_kmemorywrite_d(UINT32 addr, UINT32 value)
{
    hostdrvNT_memwrite(addr, &value, sizeof value);
}
static UINT32 word(UINT32 addr)
{
    UINT32 value;
    memcpy(&value, guest + addr, sizeof value);
    return value;
}
static int hostdrvNT_getOneEntry(Search *fi, NP2_FILE_BOTH_DIR_INFORMATION *dirInfo, WCHAR *pattern)
{
    (void)pattern;
    if (fi->cursor == 2) return 0;
    UINT32 bytesReturned;
#include "clear.inc"
    fi->hFindFile = fi;
    if (fi->cursor == 0) {
        dirInfo->EndOfFile = 12345;
        dirInfo->FileName[258] = 'x';
    }
    dirInfo->FileName[0] = 'A' + fi->cursor++;
    return bytesReturned;
}
static void enumerate(Request *invokeInfo, Search *fi)
{
    WCHAR *filePattern = NULL;
    int returnSingleEntry;
#include "query.inc"
}
static void test(Search *fi, unsigned single, unsigned length, unsigned result, unsigned bytes)
{
    Request r = {0};
    r.outBufferAddr = 8;
    r.stack.flags = single ? NP2_SL_RETURN_SINGLE_ENTRY : 0;
    r.stack.parameters.read.length = length;
    r.stack.parameters.queryDirectory.FileInformationClass = FileBothDirectoryInformation;
    memset(guest, 0x5a, sizeof guest);
    enumerate(&r, fi);
    assert(word(0) == result && word(4) == bytes);
    for (size_t i = 8 + bytes; i < sizeof guest; ++i) assert(guest[i] == 0x5a);
    if (bytes) assert(word(8 + bytes - 616) == 0);
}
int main(void)
{
    for (unsigned single = 0; single <= 1; ++single) {
        Search fi = {0};
        test(&fi, single, 615, NP2_STATUS_BUFFER_TOO_SMALL, 0);
        assert(fi.cursor == 0);
        test(&fi, single, 616, NP2_STATUS_SUCCESS, 616);
        assert(guest[8 + 94] == 'A');
        test(&fi, single, 1232, NP2_STATUS_SUCCESS, 616);
        assert(guest[8 + 94] == 'B');
        test(&fi, single, 616, NP2_STATUS_NO_MORE_FILES, 0);
    }
    for (unsigned n = 1231; n <= 1848; ++n) {
        Search fi = {0};
        unsigned two = n >= 1232;
        test(&fi, 0, n, NP2_STATUS_SUCCESS, two ? 1232 : 616);
        assert(word(8) == (two ? 616 : 0));
        assert(guest[8 + 94] == 'A' && guest[8 + 94 + 516] == 'x');
        if (two) {
            assert(guest[624 + 94] == 'B' && guest[624 + 94 + 516] == 0);
            assert(word(624 + offsetof(NP2_FILE_BOTH_DIR_INFORMATION, EndOfFile)) == 0);
        }
    }
    printf("NT directories MAX_PATH=%d: 616-byte single and multiple records OK\n", MAX_PATH);
    return 0;
}
