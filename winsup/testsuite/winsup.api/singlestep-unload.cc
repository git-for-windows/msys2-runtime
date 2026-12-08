/* singlestep-unload.cc

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details.

   Check that a program which loads the Cygwin DLL dynamically, gets the
   single-step vectored exception handler registered and then unloads the DLL
   with FreeLibrary can still handle an exception of its own.

   The first time a signal reaches a thread that is running its own code,
   _cygtls::interrupt_now() single-steps the thread and registers the
   vectored exception handler of the DLL.  That handler must be removed when
   the DLL is unloaded.  If it is not, it keeps pointing into unmapped memory,
   and the next exception raised in the process crashes it.

   The test registers the handler through the "register" test hook
   (CYGWIN_TESTING=1, CYGWIN_TEST_SINGLESTEP=register), as interrupt_now()
   would, so it does not rely on a signal being delivered in a process that
   loads the DLL dynamically.

   This program is built with MinGW and loads the DLL by itself, like cygload.
   The DLL path is its only argument.  It runs the test in a child process
   because cygrun turns a crash status such as 0xC0000005 into exit code 0,
   which automake counts as a pass.  The parent process never loads the DLL.
   It reads the real exit code of the child and passes it on.

   The test skips (exit code 77) when the hook did not fire, because then the
   handler was never registered and a clean exit means nothing. */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*init_fn) (void);

#define SKIP 77

/* Cygwin puts its TLS at the top of the stack of the thread that loads the
   DLL, and needs __CYGTLS_PADSIZE__ (12800) bytes there.  Reserve more than
   that before the CRT startup code runs, so that the TLS does not overwrite
   what the CRT keeps at the top of the stack.  The CRT calls exit() after
   main(), so this function never returns and the bytes the TLS overwrites
   are not needed again: nothing is backed up or restored.  */
extern "C" int mainCRTStartup ();

extern "C" int __stdcall
singlestep_unload_CRTStartup ()
{
  volatile char padding[32768];

  padding[0] = 0;
  int ret = mainCRTStartup ();
  padding[sizeof padding - 1] = 0;	/* keep the array alive */
  return ret;
}

static void __attribute__ ((noinline))
do_throw ()
{
  throw 1;
}

static int
child (const char *dll)
{
  SetEnvironmentVariableA ("CYGWIN_TESTING", "1");
  SetEnvironmentVariableA ("CYGWIN_TEST_SINGLESTEP", "register");

  HMODULE h = LoadLibraryA (dll);
  if (!h)
    {
      fprintf (stderr, "LoadLibrary (%s) failed: %lu\n", dll, GetLastError ());
      return 2;
    }

  init_fn dll_init = reinterpret_cast<init_fn>
    (reinterpret_cast<void *> (GetProcAddress (h, "msys_dll_init")));
  if (!dll_init)
    {
      fprintf (stderr, "cannot find msys_dll_init\n");
      return 2;
    }

  dll_init ();

  char fired[8] = "";
  if (!GetEnvironmentVariableA ("CYGWIN_TEST_SINGLESTEP_HOOK", fired,
				sizeof fired)
      || strcmp (fired, "1") != 0)
    {
      fprintf (stderr, "the register hook did not fire\n");
      return SKIP;
    }

  /* Let the threads of the DLL go back to their kernel waits before its code
     is unmapped.  */
  Sleep (200);

  if (!FreeLibrary (h))
    {
      fprintf (stderr, "FreeLibrary failed: %lu\n", GetLastError ());
      return 3;
    }

  const char *base = strrchr (dll, '/');
  const char *bs = strrchr (dll, '\\');
  if (bs && (!base || bs > base))
    base = bs;
  base = base ? base + 1 : dll;
  if (GetModuleHandleA (base))
    {
      fprintf (stderr, "DLL still loaded after FreeLibrary\n");
      return 3;
    }

  /* On x86_64 a C++ throw is dispatched through RaiseException(), so every
     registered vectored exception handler is called first, and the exception
     is then resolved by unwinding.  A handler left behind by the DLL would
     crash here.  The exception must not be resumed with
     EXCEPTION_CONTINUE_EXECUTION: the DLL also registers a vectored continue
     handler at startup, and that one is a separate issue.  */
  try
    {
      do_throw ();
    }
  catch (int)
    {
    }

  exit (0);
}

static int
parent (const char *dll)
{
  char exe[MAX_PATH];
  char cmd[2 * MAX_PATH + 32];

  if (!GetModuleFileNameA (NULL, exe, sizeof exe))
    {
      fprintf (stderr, "GetModuleFileName failed: %lu\n", GetLastError ());
      return 1;
    }
  snprintf (cmd, sizeof cmd, "\"%s\" child \"%s\"", exe, dll);

  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset (&si, 0, sizeof si);
  si.cb = sizeof si;
  if (!CreateProcessA (exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    {
      fprintf (stderr, "CreateProcess failed: %lu\n", GetLastError ());
      return 1;
    }

  if (WaitForSingleObject (pi.hProcess, 50000) != WAIT_OBJECT_0)
    {
      fprintf (stderr, "child did not finish within 50 seconds\n");
      TerminateProcess (pi.hProcess, 1);
      return 1;
    }

  DWORD ec = 1;
  GetExitCodeProcess (pi.hProcess, &ec);
  CloseHandle (pi.hProcess);
  CloseHandle (pi.hThread);

  if (ec == 0)
    return 0;
  if (ec == SKIP)
    {
      fprintf (stderr, "SKIP: precondition not reached (see child message)\n");
      return SKIP;
    }
  fprintf (stderr, "FAIL: child exit code 0x%lx\n", (unsigned long) ec);
  return 1;
}

int
main (int argc, char **argv)
{
  if (argc >= 3 && strcmp (argv[1], "child") == 0)
    return child (argv[2]);
  return parent (argc >= 2 ? argv[1] : "msys-2.0.dll");
}
