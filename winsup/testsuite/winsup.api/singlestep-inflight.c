/* Check that a signal survives a single step that is already in flight when
   interrupt_now() stops waiting for it.

   interrupt_now() sets TF in the context of the target, resumes it and waits
   10 ms for the exception handler to report the step.  The test hook (see
   singlestep-common.h) delays the handler, which runs in the target thread
   only after the step was taken and its exception is in dispatch, so the
   wait times out with the exception in flight.  Without a handler to
   consume the step the process dies with STATUS_SINGLE_STEP; with one, the
   thread goes on and the signal is delivered later.

   This test checks, in this order:
   - the hook ran and interrupt_now() timed out (else the scenario did not
     happen and a pass would mean nothing),
   - the signal arrives within a deadline,
   - the target thread survives (a TF left set in its context, or a handler
     that did not consume the step, would kill the process),
   - a second signal, without any hook, is delivered as well, so no state
     of the first attempt is left behind (an armed step would keep
     interrupt_now() from ever interrupting the thread again).

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details. */

#include "singlestep-common.h"

/* Wait for the signal handler to run.  The signal thread retries a signal
   it could not deliver yet, so how long setup_handler () retries does not
   matter to this test; polling with usleep (), a Cygwin call, only gives
   it time.  */
static int
wait_signaled (void)
{
  ULONGLONG start = GetTickCount64 ();

  while (!ss_signaled)
    {
      if (GetTickCount64 () - start > SS_DEADLINE_MS)
	return 0;
      usleep (1000);
    }
  return 1;
}

static void
scenario (void)
{
  pthread_t t;

  if (!ss_start_target (&t))
    ss_report (0, "cannot start the target thread\n");

  pthread_kill (t, SIGUSR1);

  /* The hook ran, and interrupt_now() gave up with the step in flight.  */
  ss_wait_for_timeout ();

  if (!wait_signaled ())
    ss_report (0, "the signal was not delivered after the late step\n");
  /* The spinner leaves its loop only after the signal handler ran; if the
     step had not been consumed, the process would be gone by now.  */
  pthread_join (t, NULL);

  /* Nothing of the first attempt may be left behind.  */
  ss_signaled = 0;
  ss_ready = 0;
  if (!ss_start_target (&t))
    ss_report (0, "cannot start the second target thread\n");
  pthread_kill (t, SIGUSR1);
  if (!wait_signaled ())
    ss_report (0, "the second signal was not delivered\n");
  pthread_join (t, NULL);

  ss_report (1, "survived the late single step, both signals"
	     " delivered\n");
}

int
main (int argc, char **argv)
{
  return ss_main (argc, argv, "singlestep-inflight", "inflight", scenario);
}
