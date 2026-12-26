/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Windows: what ssh runs to ask for a password or a confirmation, for the
 * File Browser. It hands the question to mfatfm in Flickterm, over the
 * loopback address, and prints the answer.
 *
 * A program and not a script: OpenSSH starts a .cmd through cmd.exe, which
 * would run commands that a server hides in its question. No console window:
 * a GUI program, whose output is the pipe that ssh gives it.
 *
 * To mfatfm: a line of JSON (as its own helper sends, plus "plain"). Back:
 * "ok", a line feed, the answer and another; anything else is a refusal. */
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *text; size_t length, size; } Text;

static void
add (Text *to, const char *bytes, size_t length)
{
  if (to->length + length + 1 > to->size)
    {
      to->size = (to->length + length + 1) * 2;
      to->text = realloc (to->text, to->size);
      if (to->text == NULL)
        exit (1);
    }
  memcpy (to->text + to->length, bytes, length);
  to->length += length;
  to->text[to->length] = '\0';
}

/* A "name": "value" of the request. */
static void
add_field (Text *to, const char *name, const wchar_t *value)
{
  int size = WideCharToMultiByte (CP_UTF8, 0, value, -1, NULL, 0, NULL, NULL);
  char *utf8 = malloc (size > 0 ? size : 1);

  if (utf8 == NULL)
    exit (1);
  utf8[0] = '\0';
  WideCharToMultiByte (CP_UTF8, 0, value, -1, utf8, size, NULL, NULL);
  add (to, "\"", 1);
  add (to, name, strlen (name));
  add (to, "\": \"", 4);
  for (const char *c = utf8; *c != '\0'; c++)
    {
      char escaped[8];
      if (*c == '"' || *c == '\\')
        add (to, escaped, (size_t) snprintf (escaped, sizeof escaped, "\\%c", *c));
      else if ((unsigned char) *c < 0x20)
        add (to, escaped, (size_t) snprintf (escaped, sizeof escaped, "\\u%04x", *c));
      else
        add (to, c, 1);
    }
  add (to, "\", ", 3);
  free (utf8);
}

static const wchar_t *
variable (const wchar_t *name)
{
  const wchar_t *value = _wgetenv (name);
  return value != NULL ? value : L"";
}

int WINAPI
wWinMain (HINSTANCE instance, HINSTANCE previous, wchar_t *line, int show)
{
  Text request = { 0 }, reply = { 0 };
  struct sockaddr_in address = { .sin_family = AF_INET, .sin_addr.s_addr = htonl (INADDR_LOOPBACK) };
  WSADATA winsock;
  SOCKET channel;
  int count = 0, got;
  char buffer[1024];
  DWORD written;
  wchar_t **arguments = CommandLineToArgvW (GetCommandLineW (), &count);
  unsigned long port = wcstoul (variable (L"MFATFM_ASKPASS_PORT"), NULL, 10);

  (void) instance; (void) previous; (void) line; (void) show;
  if (arguments == NULL || port == 0 || port > 65535 || WSAStartup (MAKEWORD (2, 2), &winsock) != 0)
    return 1;
  address.sin_port = htons ((u_short) port);
  channel = socket (AF_INET, SOCK_STREAM, 0);
  if (channel == INVALID_SOCKET || connect (channel, (struct sockaddr *) &address, sizeof address) != 0)
    return 1;

  add (&request, "{", 1);
  add_field (&request, "token", variable (L"MFATFM_ASKPASS_TOKEN"));
  add_field (&request, "context", variable (L"MFATFM_ASKPASS_CONTEXT"));
  add_field (&request, "hint", variable (L"SSH_ASKPASS_PROMPT"));
  add_field (&request, "prompt", count > 1 ? arguments[1] : L"");
  add (&request, "\"plain\": true}\n", 15);
  for (size_t sent = 0; sent < request.length; sent += (size_t) got)
    if ((got = send (channel, request.text + sent, (int) (request.length - sent), 0)) <= 0)
      return 1;

  while ((got = recv (channel, buffer, sizeof buffer, 0)) > 0)
    add (&reply, buffer, (size_t) got);
  SecureZeroMemory (buffer, sizeof buffer);
  closesocket (channel);
  if (reply.length < 4 || memcmp (reply.text, "ok\n", 3) != 0)
    return 1;
  got = WriteFile (GetStdHandle (STD_OUTPUT_HANDLE), reply.text + 3, (DWORD) (reply.length - 3), &written, NULL)
        && written == reply.length - 3;
  SecureZeroMemory (reply.text, reply.length);
  return got ? 0 : 1;
}
