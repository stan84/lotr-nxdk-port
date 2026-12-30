/****************************************************************************
    compat_nxdk.c
    Original Xbox (nxdk) storage mounting, PDCLib shims, and fatal screen
*****************************************************************************/
#include "lotr.h"

#ifdef NXDK

#include "compat_nxdk.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <hal/video.h>
#include <hal/debug.h>
#include <nxdk/mount.h>
#include <windows.h>

static char s_save_dir[64] = "D:\\saves";
static int s_storage_initialized = 0;

#if !defined(__GLIBC__)
void
bzero(void *s, size_t n)
{
    memset(s, 0, n);
}

int
strcasecmp(const char *s1, const char *s2)
{
    while (*s1 && *s2) {
        int c1 = tolower((unsigned char)*s1);
        int c2 = tolower((unsigned char)*s2);
        if (c1 != c2)
            return c1 - c2;
        s1++;
        s2++;
    }
    return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

int
strncasecmp(const char *s1, const char *s2, size_t n)
{
    size_t i = 0;
    while (i < n && *s1 && *s2) {
        int c1 = tolower((unsigned char)*s1);
        int c2 = tolower((unsigned char)*s2);
        if (c1 != c2)
            return c1 - c2;
        s1++;
        s2++;
        i++;
    }
    if (i == n)
        return 0;
    return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

char *
strdup(const char *s)
{
    size_t len;
    char *copy;
    if (!s)
        return NULL;
    len = strlen(s) + 1;
    copy = (char *)malloc(len);
    if (!copy)
        return NULL;
    memcpy(copy, s, len);
    return copy;
}

long
random(void)
{
    return (long)rand();
}
#endif

static int
ensure_dir_exists(const char *path)
{
    if (CreateDirectoryA(path, NULL))
        return 1;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static int
test_dir_writable(const char *dir)
{
    char probe[128];
    FILE *fp;
    snprintf(probe, sizeof(probe), "%s\\.lotr_write_test", dir);
    fp = fopen(probe, "wb");
    if (!fp)
        return 0;
    if (fwrite("OK", 1, 2, fp) != 2 || fflush(fp) != 0) {
        fclose(fp);
        remove(probe);
        return 0;
    }
    fclose(fp);
    remove(probe);
    return 1;
}

static void
write_xbox_title_meta(const char *dir)
{
    char meta_path[128];
    FILE *fp;
    snprintf(meta_path, sizeof(meta_path), "%s\\TitleMeta.xbx", dir);
    fp = fopen(meta_path, "rb");
    if (fp) {
        fclose(fp);
        return;
    }
    fp = fopen(meta_path, "wb");
    if (!fp)
        return;
    fputs("TitleName=Lord of the Rings\r\n", fp);
    fflush(fp);
    fclose(fp);
}

const char *
lotr_nxdk_init_storage(void)
{
    if (s_storage_initialized)
        return s_save_dir;

    s_storage_initialized = 1;

    /* Mount Xbox internal HDD Partition1 as E: (no trailing backslash per nxdk docs) */
    nxMountDrive('E', "\\Device\\Harddisk0\\Partition1");

    /* 1. Preferred standard Xbox user-data save folder: E:\UDATA\4c4f5452 ("LOTR") */
    ensure_dir_exists("E:\\UDATA");
    if (ensure_dir_exists("E:\\UDATA\\4c4f5452") &&
        test_dir_writable("E:\\UDATA\\4c4f5452")) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", "E:\\UDATA\\4c4f5452");
        write_xbox_title_meta(s_save_dir);
        return s_save_dir;
    }

    /* 2. Fallback inside E:\Games\LOTR\saves */
    ensure_dir_exists("E:\\Games");
    ensure_dir_exists("E:\\Games\\LOTR");
    if (ensure_dir_exists("E:\\Games\\LOTR\\saves") &&
        test_dir_writable("E:\\Games\\LOTR\\saves")) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", "E:\\Games\\LOTR\\saves");
        return s_save_dir;
    }

    /* 3. Fallback directly on E:\lotr_saves */
    if (ensure_dir_exists("E:\\lotr_saves") &&
        test_dir_writable("E:\\lotr_saves")) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", "E:\\lotr_saves");
        return s_save_dir;
    }

    /* 4. Last-resort fallback to D:\saves */
    ensure_dir_exists("D:\\saves");
    snprintf(s_save_dir, sizeof(s_save_dir), "%s", "D:\\saves");
    return s_save_dir;
}

const char *
lotr_nxdk_get_save_dir(void)
{
    if (!s_storage_initialized)
        return lotr_nxdk_init_storage();
    return s_save_dir;
}

void
lotr_nxdk_fatal_screen(const char *title, const char *detail)
{
    XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
    debugClearScreen();
    debugPrint("\n  Lord of the Rings (nxdk)\n");
    debugPrint("  ------------------------\n\n");
    if (title)
        debugPrint("  %s\n\n", title);
    if (detail)
        debugPrint("  %s\n\n", detail);
    debugPrint("  Expected game data path : %s\\arts.dat\n", DATA_DIRECTORY);
    debugPrint("  Savegame directory      : %s\n\n", lotr_nxdk_get_save_dir());
    debugPrint("  System will restart/exit in 12 seconds...\n");
    Sleep(12000);
}

#endif /* NXDK */
