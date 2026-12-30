/****************************************************************************
    compat_nxdk.h
    Original Xbox (nxdk) / PDCLib compatibility helpers for LOTR engine
*****************************************************************************/
#ifndef _COMPAT_NXDK_H
#define _COMPAT_NXDK_H

#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef NXDK

/* Declare PDCLib shims as real C functions (no colliding preprocessor macros
 * before <stdlib.h> / <string.h> / <strings.h> are parsed). */
#if !defined(__GLIBC__)
extern void bzero(void *s, size_t n);
extern int strcasecmp(const char *s1, const char *s2);
extern int strncasecmp(const char *s1, const char *s2, size_t n);
extern char *strdup(const char *s);
#endif

/* Mount E: partition and ensure savegame directory exists.
 * Returns active save directory path (no trailing backslash). */
extern const char *lotr_nxdk_init_storage(void);
extern const char *lotr_nxdk_get_save_dir(void);

/* Display a fatal diagnostic message directly on Xbox video output. */
extern void lotr_nxdk_fatal_screen(const char *title, const char *detail);

#endif /* NXDK */

#ifdef __cplusplus
}
#endif

#endif /* _COMPAT_NXDK_H */
