#include "BufferMan.h"

// Bounds-checked data loading from a buffer for save/load operations.
//
// Usage:
//   LoadDataFromBuffer(dst, src, size, bufStart, bufSize, "label");
//     - dst: destination pointer
//     - src: current read position
//     - size: number of bytes to load
//     - bufStart: start of the buffer
//     - bufSize: total size of the buffer
//     - "label": name of the data being loaded (for error messages)
//   Returns TRUE on success. On failure, logs a DebugMsg and returns FALSE.
BOOLEAN LoadDataFromBuffer(PTR dst, CHAR8*& src, INT32 size, CHAR8* bufStart, INT32 bufSize, const CHAR8* label)
{
    // src is a reference to the read cursor; use its value (not &src, which would be the
    // address of the pointer itself) to locate it inside the buffer.
    // Reject negative sizes explicitly: callers compute them from save-file
    // contents (counts * sizeof), and a negative value would slip past the
    // range check below and become a huge size_t in memcpy.
    // The range check itself is done in INT64 because offset+size can
    // overflow 32 bits for corrupted records.
    INT64 offset = (INT64)(src - bufStart);
    if ( size < 0 || offset < 0 || offset + size > (INT64)bufSize ) {
        gfBufferLoadFailed = TRUE;
        DebugMsg(TOPIC_JA2, DBG_LEVEL_3, String("Save file corrupted: not enough data to load %s at offset %lld size %d", label, offset, size));
        return FALSE;
    }
    memcpy(dst, src, size);
    src = src + size;
    return TRUE;
}

// 4-arg convenience form that uses the global LoadBuffer bounds. Used in LoadSavedGame() and its subfunctions.
BOOLEAN LoadDataFromBuffer(PTR dst, CHAR8*& src, INT32 size, const CHAR8* label)
{
    // Guard against use before/after LoadSavedGame installed (or cleared)
    // the buffer: a NULL start or negative size would fail every check and
    // report "corrupted save" instead of the actual misuse.
    if ( gpLoadBufferStart == NULL || giLoadBufferSize < 0 ) {
        gfBufferLoadFailed = TRUE;
        DebugMsg(TOPIC_JA2, DBG_LEVEL_3, String("LoadDataFromBuffer(%s) called with no load buffer installed", label ? label : "?"));
        return FALSE;
    }
    return LoadDataFromBuffer(dst, src, size, gpLoadBufferStart, giLoadBufferSize, label);
}
