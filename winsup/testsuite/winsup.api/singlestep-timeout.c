/* Check that a signal whose single-step wait times out because the target
   has not stepped yet does not leave the trap flag set in the target.

   interrupt_now() sets TF in the context of the target, resumes it and waits
   10 ms for the step.  The test hook (see singlestep-common.h) adds one
   suspension, so that the resume leaves the target suspended and the wait
   times out.  The target is still suspended afterwards: if TF is still set in
   its context, its next instruction raises STATUS_SINGLE_STEP with nothing
   left to handle it.

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details. */

#include "singlestep-common.h"

#define TRAP_FLAG 0x100

static void
scenario (void)
{
  pthread_t t;
  HANDLE h;
  CONTEXT ctx;
  DWORD prev;
  int tf = 0, resumes = 2, ok = 1;
  char why[160] = "";

  if (!ss_start_target (&t))
    ss_report (0, "cannot start the target thread\n");
  h = OpenThread (THREAD_ALL_ACCESS, FALSE, ss_tid);
  if (!h)
    ss_report (0, "OpenThread failed: %u\n", (unsigned) GetLastError ());

  pthread_kill (t, SIGUSR1);

  /* The hook fired and interrupt_now() timed out.  That is the only attempt
     to step the target: setup_handler()'s retries find the target still
     suspended by the hook and just leave the signal pending, so nothing
     touches the target's context after the timeout was reported (the DLL
     reports it after it has done its own cleanup).  Let the signal thread
     finish its Resume/Suspend pairs on the target before looking.  */
  ss_wait_for_timeout ();
  Sleep (50);

  /* Take our own suspension, to look at a target that stays put.  The hook's
     one is still on it, and the signal thread may hold a transient one while
     it retries, so only "not 0" is meaningful.  */
  prev = SuspendThread (h);
  if (prev == (DWORD) -1)
    ss_report (0, "SuspendThread failed: %u\n",
	       (unsigned) GetLastError ());
  if (prev == 0)
    {
      ok = 0;
      resumes = 1; /* only ours to give back */
      snprintf (why, sizeof why, "the target was not left suspended\n");
    }
  ctx.ContextFlags = CONTEXT_CONTROL;
  if (!GetThreadContext (h, &ctx))
    {
      /* Cannot look, and cannot clear TF if it is set: give back what we
	 can and let the signal below decide whether the target survives.  */
      ok = 0;
      snprintf (why, sizeof why, "GetThreadContext failed: %u\n",
		(unsigned) GetLastError ());
    }
  else
    {
      tf = (ctx.EFlags & TRAP_FLAG) != 0;
      fprintf (stderr, "target EFlags 0x%x, TF %s\n", (unsigned) ctx.EFlags,
	       tf ? "set" : "clear");
      if (tf)
	{
	  ok = 0;
	  snprintf (why, sizeof why,
		    "TF is still set in the target after the timeout\n");
	  /* So that it does not die when resumed.  */
	  ctx.EFlags &= ~TRAP_FLAG;
	  if (!SetThreadContext (h, &ctx))
	    ss_report (0, "TF is set in the target, and clearing it failed:"
		       " %u\n", (unsigned) GetLastError ());
	}
    }
  /* Balance the suspensions: ours and the hook's.  */
  while (resumes-- > 0)
    ResumeThread (h);
  CloseHandle (h);

  if (!ss_wait_flag (&ss_signaled))
    ss_report (0, "%sthe signal was not delivered\n", why);
  pthread_join (t, NULL);
  if (!ok)
    ss_report (0, "%s", why);
  ss_report (1, "TF is not left set in the target, signal delivered\n");
}

int
main (int argc, char **argv)
{
  return ss_main (argc, argv, "singlestep-timeout", "timeout", scenario);
}
