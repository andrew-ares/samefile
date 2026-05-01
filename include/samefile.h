/*
 Copyright 2026 Andrew Ares
 Permission is hereby granted, free of charge, to any person obtaining a copy of this software
 and associated documentation files (the “Software”), to deal in the Software without
 restriction, including without limitation the rights to use, copy, modify, merge, publish,
 distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
 Software is furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in all copies or
 substantial portions of the Software.

 THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 OTHER DEALINGS IN THE SOFTWARE.
*/

#ifndef GITHUB_ANDREW_ARES_SAMEFILE_H_
#define GITHUB_ANDREW_ARES_SAMEFILE_H_

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS_DEFINED_BY_SF
#define _CRT_SECURE_NO_WARNINGS
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__linux__) || defined(__APPLE__) || defined(__unix__) || defined(__MINGW32__)
#define _POSIX 1
#endif

#ifdef _POSIX
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#elif defined(_MSC_VER)
#include <io.h>
#include <windows.h>
#else
#error "Current platform is not supported"
#endif

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 199901L
#define SF_BOOL unsigned
#define SF_TRUE 1
#define SF_FALSE 0
#else
#include <stdbool.h>
typedef bool SF_BOOL;
#define SF_TRUE true
#define SF_FALSE false
#endif

#ifdef _MSC_VER
#define strdup _strdup
#define fileno _fileno
typedef BOOL (WINAPI *PfnGetFileInformationByHandleEx)(HANDLE, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD);
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

static char *sf_format_error(const char *action, const char *path, const char *err_msg);

#ifdef _MSC_VER
static char *sf_format_win32_error(const char *action, const char *path, DWORD err_code);
static void sf_trim_win32_message(char *msg);
static SF_BOOL sf_should_fallback_file_id_info(DWORD err_code);
#endif

struct SFHandle;

typedef union SFValue {
  struct SFHandle *h;
  SF_BOOL v;
} SFValue;

typedef struct SFResult {
  SF_BOOL is_err;
  union {
    SFValue value;
    char *err;
  } data;
} SFResult;

static void sf_free_result(const SFResult r) {
  if (r.is_err && r.data.err) {
    free(r.data.err);
  }
}

typedef struct SFHandle {
  FILE *file;
#ifdef _POSIX
  dev_t dev;
  ino_t ino;
#elif defined(_MSC_VER)
  HANDLE hd;
#endif
} SFHandle;

static SFResult sf_init_handle(const char *path) {
  SFResult r = {0};
  SFHandle *h;
  FILE     *fp;
  int      fd;

#ifdef _POSIX
  struct stat st;
#elif defined(_MSC_VER)
  intptr_t    hp;
#endif

  h = (SFHandle *)malloc(sizeof(SFHandle));
  if (!h) {
    r.is_err = SF_TRUE;
    r.data.err = strdup("memory allocation failed");
    return r;
  }

  fp = fopen(path, "r");
  if (!fp) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_error("failed to open", path, strerror(errno));

    free(h);
    return r;
  }

  fd = fileno(fp);
  if (fd == -1) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_error("failed to get fd for", path, strerror(errno));

    fclose(fp);
    free(h);
    return r;
  }

#ifdef _POSIX
  if (fstat(fd, &st) == -1) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_error("failed to get stat for", path, strerror(errno));

    fclose(fp);
    free(h);
    return r;
  }

  h->dev = st.st_dev;
  h->ino = st.st_ino;
#elif defined(_MSC_VER)
  hp = _get_osfhandle(fd);
  if (hp == -1) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_error("failed to get os handle for", path, strerror(errno));

    fclose(fp);
    free(h);
    return r;
  }

  h->hd = (HANDLE)hp;
#endif

  h->file = fp;
  r.data.value.h = h;

  return r;
}

static SFResult sf_handle_equal(SFHandle *h1, const char *p1, SFHandle *h2, const char *p2) {
  SFResult r = {0};

#ifdef _POSIX
  (void)p1;
  (void)p2;
  r.data.value.v = (h1->dev == h2->dev && h1->ino == h2->ino) ? SF_TRUE : SF_FALSE;
  return r;
#elif defined(_MSC_VER)
  HMODULE                         hm;
  PfnGetFileInformationByHandleEx getInfo;
  SF_BOOL                         use_fallback;
  DWORD                           err_code;

  FILE_ID_INFO                    info1;
  FILE_ID_INFO                    info2;

  BY_HANDLE_FILE_INFORMATION      old_info1;
  BY_HANDLE_FILE_INFORMATION      old_info2;

  hm = GetModuleHandleA("kernel32.dll");
  if (!hm) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_win32_error("failed to get module handle for", "kernel32.dll", GetLastError());
    return r;
  }

  getInfo = (PfnGetFileInformationByHandleEx)GetProcAddress(hm, "GetFileInformationByHandleEx");
  use_fallback = SF_FALSE;

  if (getInfo) {
    if (!getInfo(h1->hd, FileIdInfo, &info1, (DWORD)sizeof(info1))) {
      err_code = GetLastError();
      if (sf_should_fallback_file_id_info(err_code)) {
        use_fallback = SF_TRUE;
      } else {
        r.is_err = SF_TRUE;
        r.data.err = sf_format_win32_error("failed to query file id for", p1, err_code);
        return r;
      }
    }

    if (!use_fallback && !getInfo(h2->hd, FileIdInfo, &info2, (DWORD)sizeof(info2))) {
      err_code = GetLastError();
      if (sf_should_fallback_file_id_info(err_code)) {
        use_fallback = SF_TRUE;
      } else {
        r.is_err = SF_TRUE;
        r.data.err = sf_format_win32_error("failed to query file id for", p2, err_code);
        return r;
      }
    }

    if (!use_fallback) {
      r.data.value.v = (info1.VolumeSerialNumber == info2.VolumeSerialNumber &&
                        memcmp(&info1.FileId, &info2.FileId, sizeof(FILE_ID_128)) == 0) ? SF_TRUE : SF_FALSE;
      return r;
    }
  } else {
    err_code = GetLastError();
    if (err_code != ERROR_PROC_NOT_FOUND) {
      r.is_err = SF_TRUE;
      r.data.err = sf_format_win32_error("failed to get GetFileInformationByHandleEx", NULL, err_code);
      return r;
    }
  }

  if (!GetFileInformationByHandle(h1->hd, &old_info1)) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_win32_error("failed to query file information for", p1, GetLastError());
    return r;
  }

  if (!GetFileInformationByHandle(h2->hd, &old_info2)) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_win32_error("failed to query file information for", p2, GetLastError());
    return r;
  }

  if (old_info1.dwVolumeSerialNumber == old_info2.dwVolumeSerialNumber &&
      old_info1.nFileIndexHigh == old_info2.nFileIndexHigh &&
      old_info1.nFileIndexLow == old_info2.nFileIndexLow) {
    /*
     * MSDN documents that the 64-bit file index is not guaranteed to be
     * unique on ReFS, so the fallback also compares timestamps and size to
     * reduce collision risk.
     */
    r.data.value.v = (old_info1.ftCreationTime.dwHighDateTime == old_info2.ftCreationTime.dwHighDateTime &&
                      old_info1.ftCreationTime.dwLowDateTime == old_info2.ftCreationTime.dwLowDateTime &&
                      old_info1.ftLastAccessTime.dwHighDateTime == old_info2.ftLastAccessTime.dwHighDateTime &&
                      old_info1.ftLastAccessTime.dwLowDateTime == old_info2.ftLastAccessTime.dwLowDateTime &&
                      old_info1.ftLastWriteTime.dwHighDateTime == old_info2.ftLastWriteTime.dwHighDateTime &&
                      old_info1.ftLastWriteTime.dwLowDateTime == old_info2.ftLastWriteTime.dwLowDateTime &&
                      old_info1.nFileSizeHigh == old_info2.nFileSizeHigh &&
                      old_info1.nFileSizeLow == old_info2.nFileSizeLow) ? SF_TRUE : SF_FALSE;
    return r;
  }

  r.data.value.v = SF_FALSE;
  return r;
#endif
}

static void sf_free_handle(SFHandle *h) {
  if (h->file) {
    fclose(h->file);
  }
  free(h);
}

static SFResult sf_is_same_file(const char *p1, const char *p2) {
  SFResult r = {0};
  SFResult r1;
  SFResult r2;

  if (p1 == NULL || p2 == NULL) {
    r.is_err = SF_TRUE;
    r.data.err = sf_format_error(NULL, NULL, "invalid arguments");
    return r;
  }

  r1 = sf_init_handle(p1);
  if (r1.is_err) {
    return r1;
  }

  r2 = sf_init_handle(p2);
  if (r2.is_err) {
    sf_free_handle(r1.data.value.h);
    return r2;
  }

  r = sf_handle_equal(r1.data.value.h, p1, r2.data.value.h, p2);

  sf_free_handle(r1.data.value.h);
  sf_free_handle(r2.data.value.h);

  return r;
}

static char *sf_format_error(const char *action, const char *path, const char *err_msg) {
  const size_t action_len = action ? strlen(action) : 0;
  const size_t path_len   = path ? strlen(path) : 0;
  const size_t err_len    = err_msg ? strlen(err_msg) : 0;
  const size_t total_len  = action_len + path_len + err_len + 6;

  char *buf               = malloc(total_len);

  if (buf) {
    if (action) {
      strcpy(buf, action);
    } else if (err_msg) {
      strcpy(buf, err_msg);
      return buf;
    } else {
      buf[0] = '\0';
    }

    if (path) {
      strcat(buf, " '");
      strcat(buf, path);
      strcat(buf, "'");
    }

    if (err_msg) {
      strcat(buf, ": ");
      strcat(buf, err_msg);
    }
  }

  return buf;
}

#ifdef _MSC_VER
static char *sf_format_win32_error(const char *action, const char *path, DWORD err_code) {
  LPSTR sys_msg;
  DWORD flags;
  DWORD msg_len;
  char err_code_buf[48];
  char *detail;
  char *formatted;
  size_t detail_len;

  sys_msg = NULL;
  flags   = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
  msg_len = FormatMessageA(flags, NULL,err_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&sys_msg, 0, NULL);

  sprintf(err_code_buf, "Win32 error %lu", (unsigned long)err_code);

  if (msg_len != 0 && sys_msg != NULL) {
    sf_trim_win32_message(sys_msg);

    if (sys_msg[0] != '\0') {
      detail_len = strlen(sys_msg) + strlen(err_code_buf) + 4;
      detail     = (char *)malloc(detail_len);

      if (!detail) {
        LocalFree(sys_msg);
        return NULL;
      }

      strcpy(detail, sys_msg);
      strcat(detail, " (");
      strcat(detail, err_code_buf);
      strcat(detail, ")");

      LocalFree(sys_msg);

      formatted = sf_format_error(action, path, detail);
      free(detail);
      return formatted;
    }

    LocalFree(sys_msg);
  }

  return sf_format_error(action, path, err_code_buf);
}

static void sf_trim_win32_message(char *msg) {
  size_t len;
  char ch;

  if (!msg) {
    return;
  }

  len = strlen(msg);
  while (len > 0) {
    ch = msg[len - 1];
    if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '\t') {
      msg[len - 1] = '\0';
      --len;
    } else {
      break;
    }
  }
}

static SF_BOOL sf_should_fallback_file_id_info(DWORD err_code) {
  return (err_code == ERROR_INVALID_PARAMETER ||
          err_code == ERROR_INVALID_FUNCTION ||
          err_code == ERROR_NOT_SUPPORTED ||
          err_code == ERROR_CALL_NOT_IMPLEMENTED) ? SF_TRUE : SF_FALSE;
}
#endif

#ifdef __cplusplus
}
#endif

#ifdef _CRT_SECURE_NO_WARNINGS_DEFINED_BY_SF
#undef _CRT_SECURE_NO_WARNINGS
#endif

#endif /* GITHUB_ANDREW_ARES_SAMEFILE_H_ */
