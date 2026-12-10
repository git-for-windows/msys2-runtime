/* Check that a signal is still delivered to a thread that runs only its own
   code when another vectored exception handler consumes the single step of
   interrupt_now().

   interrupt_now() sets TF in the context of the target, resumes it and waits
   for the single step to be reported by Cygwin's own vectored exception
   handler.  A vectored exception handler registered ahead of Cygwin's (first
   argument 1 of AddVectoredExceptionHandler) sees the exception first.  Here
   it clears TF in the context and resumes the thread with
   EXCEPTION_CONTINUE_EXECUTION, so Cygwin's handler never sees the step.  The
   target keeps running, so the single step must not stay armed: the signal
   must still be delivered, although the target never enters the Cygwin DLL or
   any other DLL.

   The scenario runs in a child, like the other single-step tests (see
   singlestep-common.h), so that a crash of the child is not taken for a
   pass.  No hook is needed.  The result is decided on values saved right
   after the wait, before any call into Cygwin, where a pending signal could
   arrive.

   The test skips (exit status 77) if the other handler did not consume a
   single step, and on targets other than x86_64.

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details. */

#include "singlestep-common.h"

#define TRAP_FLAG 0x100

static volatile LONG eaten;

/* Registered ahead of Cygwin's handler: consumes the first single step of
   the target.  */
static LONG CALLBACK
eater (EXCEPTION_POINTERS *ep)
{
  if (ep->ExceptionRecord->ExceptionCode == (DWORD) STATUS_SINGLE_STEP
      && ss_tid != 0
      && GetCurrentThreadId () == ss_tid
      && eaten == 0)
    {
      ep->ContextRecord->EFlags &= ~TRAP_FLAG;
      eaten++;
      return EXCEPTION_CONTINUE_EXECUTION;
    }
  return EXCEPTION_CONTINUE_SEARCH;
}

static void
scenario (void)
{
  pthread_t t;
  int delivered;
  LONG ate;

  if (!AddVectoredExceptionHandler (1, eater))
    ss_report (0, "AddVectoredExceptionHandler failed: %u\n",
	       (unsigned) GetLastError ());
  if (!ss_start_target (&t))
    ss_report (0, "cannot start the target thread\n");

  pthread_kill (t, SIGUSR1);

  /* The target only spins in its own code, and the wait uses Sleep (), so
     nothing calls into Cygwin until both values are saved.  */
  delivered = ss_wait_flag (&ss_signaled);
  ate = eaten;

  if (ate == 0)
    {
      fprintf (stderr, "SKIP: the single step was not consumed by the other"
	       " handler\n");
      exit (77);
    }
  if (!delivered)
    /* The spinner never stops, so do not join it.  */
    ss_report (0, "the signal was not delivered after another handler"
	       " consumed the single step\n");
  pthread_join (t, NULL);
  ss_report (1, "the signal was delivered after another handler consumed"
	     " the single step\n");
}

int
main (int argc, char **argv)
{
  return ss_main (argc, argv, "singlestep-other-handler", NULL, scenario);
}
