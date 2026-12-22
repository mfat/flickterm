/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The portable flickterm: one .exe that holds the folder the installer
 * installs, as a zip. The first start unpacks it to
 * %LOCALAPPDATA%\flickterm-portable\ID; every start runs flickterm.exe from
 * there with the same arguments, directory and standard handles, waits for
 * it and returns its exit status. Built by build-installer.sh, which defines
 * PAYLOAD_ID (the version and a hash of the zip: another build unpacks anew).
 *
 * Windows' own tar.exe (10 1803 and later) unpacks. */
#ifndef UNICODE
# define UNICODE
#endif
#include <windows.h>
#include <shlobj.h>
#include <stdlib.h>
#include <wchar.h>

#define WIDEN_(s) L##s
#define WIDEN(s) WIDEN_ (s)
#define ID WIDEN (PAYLOAD_ID)
#define PATH_MAX_CHARS 32768   /* what Windows takes at most, with a \\?\ prefix */
#define STALE_HOURS 24

static wchar_t *
join (const wchar_t *a, const wchar_t *b)
{
  size_t size = wcslen (a) + wcslen (b) + 1;
  wchar_t *s = malloc (size * sizeof *s);
  if (s == NULL)
    ExitProcess (127);
  wcscpy (s, a);
  wcscat (s, b);
  return s;
}

static BOOL
exists (const wchar_t *path)
{
  return GetFileAttributesW (path) != INVALID_FILE_ATTRIBUTES;
}

static int
fail (const wchar_t *text)
{
  MessageBoxW (NULL, text, L"Flickterm", MB_OK | MB_ICONERROR);
  return 127;
}

/* A folder and all in it. Links are removed, not followed. */
static void
remove_tree (const wchar_t *path)
{
  WIN32_FIND_DATAW found;
  wchar_t *pattern = join (path, L"\\*");
  HANDLE search = FindFirstFileW (pattern, &found);

  if (search != INVALID_HANDLE_VALUE)
    {
      do
        {
          if (wcscmp (found.cFileName, L".") == 0 || wcscmp (found.cFileName, L"..") == 0)
            continue;
          wchar_t *folder = join (path, L"\\");
          wchar_t *child = join (folder, found.cFileName);
          if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            DeleteFileW (child);
          else if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            RemoveDirectoryW (child);
          else
            remove_tree (child);
          free (child);
          free (folder);
        }
      while (FindNextFileW (search, &found));
      FindClose (search);
    }
  RemoveDirectoryW (path);
  free (pattern);
}

/* Moving a folder fails while a program runs from it, or a virus scanner
 * looks at it: the latter passes. */
static BOOL
move_folder (const wchar_t *from, const wchar_t *to, int tries)
{
  while (tries-- > 0)
    {
      if (MoveFileExW (from, to, 0))
        return TRUE;
      if (exists (to))
        return FALSE;
      Sleep (100);
    }
  return FALSE;
}

static BOOL
write_payload (const wchar_t *path)
{
  HRSRC resource = FindResourceW (NULL, L"PAYLOAD", (const wchar_t *) RT_RCDATA);
  HGLOBAL loaded = resource != NULL ? LoadResource (NULL, resource) : NULL;
  const BYTE *data = loaded != NULL ? LockResource (loaded) : NULL;
  DWORD size = resource != NULL ? SizeofResource (NULL, resource) : 0, written = 0;
  HANDLE file;
  BOOL ok;

  if (data == NULL)
    return FALSE;
  file = CreateFileW (path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (file == INVALID_HANDLE_VALUE)
    return FALSE;
  ok = WriteFile (file, data, size, &written, NULL) && written == size;
  CloseHandle (file);
  return ok;
}

/* tar -xf payload.zip, in @folder. */
static BOOL
unzip (const wchar_t *folder)
{
  wchar_t system[MAX_PATH];
  STARTUPINFOW startup = { .cb = sizeof startup };
  PROCESS_INFORMATION process;
  DWORD status = 1;
  wchar_t command[] = L"tar.exe -xf payload.zip";

  if (GetSystemDirectoryW (system, MAX_PATH) == 0)
    return FALSE;
  wchar_t *tar = join (system, L"\\tar.exe");
  if (CreateProcessW (tar, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, folder, &startup, &process))
    {
      WaitForSingleObject (process.hProcess, INFINITE);
      GetExitCodeProcess (process.hProcess, &status);
      CloseHandle (process.hThread);
      CloseHandle (process.hProcess);
    }
  free (tar);
  return status == 0;
}

/* Other versions, unless one runs; and what a start that was cut short left. */
static void
remove_others (const wchar_t *base)
{
  WIN32_FIND_DATAW found;
  wchar_t *pattern = join (base, L"*");
  HANDLE search = FindFirstFileW (pattern, &found);
  FILETIME now;

  GetSystemTimeAsFileTime (&now);
  if (search != INVALID_HANDLE_VALUE)
    {
      do
        {
          ULONGLONG age = (((ULONGLONG) now.dwHighDateTime << 32) | now.dwLowDateTime)
                          - (((ULONGLONG) found.ftCreationTime.dwHighDateTime << 32) | found.ftCreationTime.dwLowDateTime);
          const wchar_t *name = found.cFileName;
          size_t length = wcslen (name);

          if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name[0] == L'.' || wcscmp (name, ID) == 0)
            continue;
          /* One being unpacked by another start right now is left alone. */
          if (wcsstr (name, L".new-") != NULL && age < (ULONGLONG) STALE_HOURS * 3600 * 10000000)
            continue;
          wchar_t *path = join (base, name);
          if (length > 4 && wcscmp (name + length - 4, L".old") == 0)
            remove_tree (path);
          else
            {
              wchar_t *old = join (path, L".old");
              if (move_folder (path, old, 1))
                remove_tree (old);
              free (old);
            }
          free (path);
        }
      while (FindNextFileW (search, &found));
      FindClose (search);
    }
  free (pattern);
}

/* Unpacked beside its place and moved there when complete: a start that is
 * cut short, or two at once, never leave half of it. */
static BOOL
unpack (const wchar_t *base, const wchar_t *folder, const wchar_t *program)
{
  wchar_t suffix[32];

  swprintf (suffix, 32, L".new-%lu", (unsigned long) GetCurrentProcessId ());
  wchar_t *fresh = join (folder, suffix);
  wchar_t *zip = join (fresh, L"\\payload.zip");
  BOOL ok;

  CreateDirectoryW (base, NULL);
  remove_tree (fresh);
  ok = CreateDirectoryW (fresh, NULL) && write_payload (zip) && unzip (fresh);
  DeleteFileW (zip);
  if (ok)
    ok = move_folder (fresh, folder, 100);
  if (!ok)
    remove_tree (fresh);
  free (zip);
  free (fresh);
  return ok || exists (program);   /* another start got there first */
}

/* The command line after the program's name, as it was given. */
static const wchar_t *
arguments (void)
{
  const wchar_t *p = GetCommandLineW ();

  if (*p == L'"')
    {
      for (p++; *p != L'\0' && *p != L'"'; p++)
        ;
      if (*p == L'"')
        p++;
    }
  else
    while (*p != L'\0' && *p != L' ' && *p != L'\t')
      p++;
  return p;
}

int WINAPI
wWinMain (HINSTANCE instance, HINSTANCE previous, PWSTR line, int show)
{
  static wchar_t self[PATH_MAX_CHARS];
  STARTUPINFOW startup;
  PROCESS_INFORMATION process;
  PWSTR local = NULL;
  DWORD status = 127;

  if (FAILED (SHGetKnownFolderPath (&FOLDERID_LocalAppData, 0, NULL, &local)))
    return fail (L"Flickterm could not find your folder for app data.");
  wchar_t *base = join (local, L"\\flickterm-portable\\");
  wchar_t *folder = join (base, ID);
  wchar_t *program = join (folder, L"\\flickterm\\bin\\flickterm.exe");

  if (!exists (program))
    {
      remove_tree (folder);   /* incomplete: something was deleted from it */
      if (!unpack (base, folder, program))
        return fail (L"Flickterm could not be unpacked. Check that there is enough free space on the disk.");
      remove_others (base);
    }

  /* For the login item (src/flick-autostart.c): this file, not the copy. */
  if (GetModuleFileNameW (NULL, self, PATH_MAX_CHARS) > 0)
    SetEnvironmentVariableW (L"FLICKTERM_PORTABLE", self);

  wchar_t *quoted = join (L"\"", program);
  wchar_t *closed = join (quoted, L"\"");
  wchar_t *command = join (closed, arguments ());
  GetStartupInfoW (&startup);
  if (!CreateProcessW (program, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process))
    return fail (L"Flickterm could not be started.");
  AllowSetForegroundWindow (process.dwProcessId);
  CloseHandle (process.hThread);
  WaitForSingleObject (process.hProcess, INFINITE);
  GetExitCodeProcess (process.hProcess, &status);
  return (int) status;
}
