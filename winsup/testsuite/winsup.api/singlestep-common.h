/* Helpers for singlestep-timeout.c, singlestep-inflight.c and
   singlestep-other-handler.c.

   These tests exercise the single-step wait in _cygtls::interrupt_now().
   The DLL has a one-shot test hook for each of the first two (see
   singlestep_test_hook () in exceptions.cc); a test that needs no hook
   passes NULL.  The hook fires only if
   CYGWIN_TESTING and CYGWIN_TEST_SINGLESTEP are set, and the DLL reads both
   once at startup (initial_env () in dcrt0.cc) from the Win32 environment.
   A child made by fork () or by fork () and exec () does not get the POSIX
   environment as its Win32 environment, so it would never see them.  So
   the parent sets the variables in its own Win32 environment and starts the
   child with CreateProcess, as cygrun does.  The child is a new Cygwin
   process that reads the full Win32 environment.
   The hook reports back through the Win32 environment variables
   CYGWIN_TEST_SINGLESTEP_HOOK and CYGWIN_TEST_SINGLESTEP_TIMEOUT.

   A failure of what these tests check can kill the process with
   STATUS_SINGLE_STEP (0x80000004), and cygrun turns that exit code into
   one that looks like success.  So the scenario runs in the child, and the
   parent decides from the exit code of the child: 0 is a pass, 1 is a
   failure that the child explained on stderr, and anything else is a
   failure, including 0x80000004.

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details. */

#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <windows.h>

#define SS_DEADLINE_MS 10000
#define SS_PARENT_DEADLINE_MS 40000

static volatile int ss_ready;
static volatile int ss_signaled;
static volatile DWORD ss_tid;
static volatile unsigned long long ss_spin;

static void
ss_handler (int sig)
{
  ss_signaled = 1;
}

/* The target of the signal: spins in user code, so that interrupt_now() has
   an instruction to single-step.  */
static void *
ss_spinner (void *arg)
{
  ss_tid = GetCurrentThreadId ();
  ss_ready = 1;
  while (!ss_signaled)
    ss_spin++;
  return NULL;
}

static int
ss_wait_flag (volatile int *flag)
{
  ULONGLONG start = GetTickCount64 ();

  while (!*flag)
    {
      if (GetTickCount64 () - start > SS_DEADLINE_MS)
	return 0;
      Sleep (1);
    }
  return 1;
}

static int
ss_wait_env (const char *name, char *val, DWORD size)
{
  ULONGLONG start = GetTickCount64 ();
  DWORD n;

  while ((n = GetEnvironmentVariableA (name, val, size)) == 0 || n >= size)
    {
      if (GetTickCount64 () - start > SS_DEADLINE_MS)
	return 0;
      Sleep (1);
    }
  return 1;
}

/* Start the spinner thread, with the SIGUSR1 handler installed.  */
static int
ss_start_target (pthread_t *t)
{
  struct sigaction sa;

  memset (&sa, 0, sizeof sa);
  sa.sa_handler = ss_handler;
  if (sigaction (SIGUSR1, &sa, NULL) < 0
      || pthread_create (t, NULL, ss_spinner, NULL) != 0
      || !ss_wait_flag (&ss_ready))
    return 0;
  Sleep (100); /* let it settle into the loop */
  return 1;
}

/* Say how the scenario ended on stderr, and exit with 0 for a pass and 1 for
   a failure.  */
static void
ss_report (int ok, const char *fmt, ...)
{
  char msg[256], line[320];
  va_list ap;

  va_start (ap, fmt);
  vsnprintf (msg, sizeof msg, fmt, ap);
  va_end (ap);
  snprintf (line, sizeof line, "RESULT %s %s", ok ? "PASS" : "FAIL", msg);
  fputs (line, stderr);
  exit (ok ? 0 : 1);
}

/* Wait for the attempt to end in the timeout the hook forces, and check that
   the hook ran.  */
static void
ss_wait_for_timeout (void)
{
  char val[32], testing[32] = "", trigger[32] = "";
  int timeout = ss_wait_env ("CYGWIN_TEST_SINGLESTEP_TIMEOUT", val,
			     sizeof val);
  int hook = GetEnvironmentVariableA ("CYGWIN_TEST_SINGLESTEP_HOOK", NULL, 0);

  if (timeout && hook)
    {
      fprintf (stderr, "the hook and the timeout ran\n");
      return;
    }
  GetEnvironmentVariableA ("CYGWIN_TESTING", testing, sizeof testing);
  GetEnvironmentVariableA ("CYGWIN_TEST_SINGLESTEP", trigger, sizeof trigger);
  ss_report (0, "the hook or the timeout did not run (hook %d, timeout %d,"
	     " signal delivered %d, CYGWIN_TESTING \"%s\","
	     " CYGWIN_TEST_SINGLESTEP \"%s\")\n",
	     hook != 0, timeout, ss_signaled, testing, trigger);
}

typedef void (*ss_scenario_t) (void);

/* Parent: run the scenario in a child that has the hook enabled (none if
   HOOK is NULL) and decide from its exit code.  Child ("child" argument):
   run the scenario.  The scenario reports on stderr and by its exit code
   only.  Where there is no hook (not x86_64), or if the scenario exits with
   77 because its precondition was not met, exit with 77, which automake
   takes as SKIP.  */
static int
ss_main (int argc, char **argv, const char *name, const char *hook,
	 ss_scenario_t scenario)
{
#ifndef __x86_64__
  printf ("SKIP: %s: x86_64 only\n", name);
  return 77;
#else
  char exe[MAX_PATH], cmd[MAX_PATH + 16];
  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  DWORD res, code = 1;

  if (argc > 1 && strcmp (argv[1], "child") == 0)
    {
      scenario ();
      return 2; /* not reached: the scenario always reports */
    }

  if (!GetModuleFileNameA (NULL, exe, sizeof exe))
    {
      printf ("FAIL: %s: GetModuleFileName failed: %u\n", name,
	      (unsigned) GetLastError ());
      return 1;
    }
  snprintf (cmd, sizeof cmd, "\"%s\" child", exe);

  memset (&si, 0, sizeof si);
  memset (&pi, 0, sizeof pi);
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = GetStdHandle (STD_INPUT_HANDLE);
  si.hStdOutput = GetStdHandle (STD_OUTPUT_HANDLE);
  si.hStdError = GetStdHandle (STD_ERROR_HANDLE);
  if (si.hStdInput)
    SetHandleInformation (si.hStdInput, HANDLE_FLAG_INHERIT,
			  HANDLE_FLAG_INHERIT);
  if (si.hStdOutput)
    SetHandleInformation (si.hStdOutput, HANDLE_FLAG_INHERIT,
			  HANDLE_FLAG_INHERIT);
  if (si.hStdError)
    SetHandleInformation (si.hStdError, HANDLE_FLAG_INHERIT,
			  HANDLE_FLAG_INHERIT);

  /* The child reads these from the Win32 environment at startup.  */
  SetEnvironmentVariableA ("CYGWIN_TESTING", "1");
  SetEnvironmentVariableA ("CYGWIN_TEST_SINGLESTEP", hook);
  fflush (stdout);
  fflush (stderr);
  if (!CreateProcessA (NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    {
      printf ("FAIL: %s: CreateProcess failed: %u\n", name,
	      (unsigned) GetLastError ());
      return 1;
    }
  CloseHandle (pi.hThread);

  res = WaitForSingleObject (pi.hProcess, SS_PARENT_DEADLINE_MS);
  if (res == WAIT_TIMEOUT)
    {
      TerminateProcess (pi.hProcess, 1);
      CloseHandle (pi.hProcess);
      printf ("FAIL: %s: the child did not finish\n", name);
      fflush (stdout);
      return 1;
    }
  if (res != WAIT_OBJECT_0 || !GetExitCodeProcess (pi.hProcess, &code))
    {
      printf ("FAIL: %s: cannot wait for the child: %u\n", name,
	      (unsigned) GetLastError ());
      CloseHandle (pi.hProcess);
      return 1;
    }
  CloseHandle (pi.hProcess);

  if (code == 0)
    printf ("PASS: %s: the child reported success\n", name);
  else if (code == 77)
    printf ("SKIP: %s: the child skipped (see above)\n", name);
  else if (code == 1)
    printf ("FAIL: %s: the child reported a failure (see above)\n", name);
  else if (code == 0x80000004)
    printf ("FAIL: %s: the child died with STATUS_SINGLE_STEP\n", name);
  else
    printf ("FAIL: %s: the child exited with code 0x%x\n", name,
	    (unsigned) code);
  fflush (stdout);
  return code == 77 ? 77 : code != 0;
#endif
}
