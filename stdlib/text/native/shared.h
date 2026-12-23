#ifndef VO4_TEXT_SHARED_H
#define VO4_TEXT_SHARED_H

#include <stdint.h>
#include <string.h>

/* Valid UTF-8, borrowed only for this call. The caller owns the empty
   output slot. Append returns a fresh view and invalidates older views.
   Failure unwinds through the caller and never returns. */
typedef struct { const char *bytes; size_t length; } VoTextSpan;
/* Borrowed access to one compiler-tracked output slot. The sink owns no
   storage of its own and cannot outlive the synchronous native call. */
typedef struct { void *slot; } VoTextResult;
static int vo_text_valid(VoTextSpan);
static VoTextSpan vo_text_item(const void *, size_t);
static size_t vo_text_decode(const char *, uint32_t *);
static void vo_text_fail(const char *);
static void vo_text_reserve(void *, size_t);
static VoTextSpan vo_text_append(void *, VoTextSpan);

#endif
