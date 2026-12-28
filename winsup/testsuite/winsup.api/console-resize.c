/* Check that resizing the console does not swallow keyboard input.

   This file is part of Cygwin.

   This software is a copyrighted work licensed under the terms of the
   Cygwin license.  Please consult the file "CYGWIN_LICENSE" for details. */

#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <windows.h>

#define ROUNDS 8

static volatile sig_atomic_t resized;

/* read() calls this handler while it does not hold the input mutex.  Stay
   here for longer than the 40 ms polling interval of cons_master_thread(),
   so that it takes the resize event out of the input buffer meanwhile. */
static void
winch_handler (int sig)
{
  resized++;
  usleep (150000);
}

/* Resize the window, and type a key when read() is waiting again. */
static DWORD WINAPI
resize_and_type (void *arg)
{
  HANDLE input = CreateFileW (L"CONIN$", GENERIC_READ | GENERIC_WRITE,
			      FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
			      OPEN_EXISTING, 0, NULL);
  HANDLE output = CreateFileW (L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
			       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
			       OPEN_EXISTING, 0, NULL);
  assert (input != INVALID_HANDLE_VALUE && output != INVALID_HANDLE_VALUE);
  Sleep (500);
  for (int i = 0; i < ROUNDS; i++)
    {
      CONSOLE_SCREEN_BUFFER_INFO info;
      INPUT_RECORD resize[2] = { { .EventType = MOUSE_EVENT },
				 { .EventType = WINDOW_BUFFER_SIZE_EVENT } };
      INPUT_RECORD record = { .EventType = KEY_EVENT };
      /* In half of the rounds, let a mouse event come first, so that read()
	 notices the new size at that event.  Skip it in the others. */
      DWORD skip = i % 4 < 2 ? 1 : 0;
      DWORD written;

      assert (GetConsoleScreenBufferInfo (output, &info));
      info.srWindow.Bottom += i % 2 ? 1 : -1;
      assert (SetConsoleWindowInfo (output, TRUE, &info.srWindow));
      resize[1].Event.WindowBufferSizeEvent.dwSize = info.dwSize;
      assert (WriteConsoleInputW (input, resize + skip, 2 - skip, &written));
      Sleep (400);

      record.Event.KeyEvent.bKeyDown = TRUE;
      record.Event.KeyEvent.wRepeatCount = 1;
      record.Event.KeyEvent.wVirtualKeyCode = 'A' + i;
      record.Event.KeyEvent.uChar.UnicodeChar = L'a' + i;
      assert (WriteConsoleInputW (input, &record, 1, &written));
      Sleep (100);
    }
  /* Do not leave read() waiting if keys have been lost. */
  for (int i = 0; i < ROUNDS; i++)
    {
      INPUT_RECORD record = { .EventType = KEY_EVENT };
      DWORD written;
      record.Event.KeyEvent.bKeyDown = TRUE;
      record.Event.KeyEvent.wRepeatCount = 1;
      record.Event.KeyEvent.wVirtualKeyCode = VK_OEM_PERIOD;
      record.Event.KeyEvent.uChar.UnicodeChar = L'.';
      assert (WriteConsoleInputW (input, &record, 1, &written));
    }
  return 0;
}

int
main (int argc, char **argv)
{
  char exe[MAX_PATH], command[MAX_PATH + 32], typed[ROUNDS + 1] = "";
  struct sigaction action = { .sa_handler = winch_handler,
			      .sa_flags = SA_RESTART };
  struct termios tio;
  DWORD result;

  if (argc == 1)
    {
      STARTUPINFOA startup = { .cb = sizeof (startup),
			      .dwFlags = STARTF_USESHOWWINDOW,
			      .wShowWindow = SW_HIDE };
      PROCESS_INFORMATION process;
      result = GetModuleFileNameA (NULL, exe, sizeof (exe));
      assert (result > 0 && result < sizeof (exe));
      snprintf (command, sizeof (command), "\"%s\" worker", exe);
      assert (CreateProcessA (exe, command, NULL, NULL, FALSE,
			     CREATE_NEW_CONSOLE, NULL, NULL,
			     &startup, &process));
      assert (WaitForSingleObject (process.hProcess, INFINITE)
	      == WAIT_OBJECT_0);
      assert (GetExitCodeProcess (process.hProcess, &result));
      assert (CloseHandle (process.hThread));
      assert (CloseHandle (process.hProcess));
      if (result)
	fprintf (stderr, "%u of %d keys lost after a resize\n", result,
		 ROUNDS);
      return result != 0;
    }

  assert (tcgetattr (STDIN_FILENO, &tio) == 0);
  tio.c_lflag &= ~(ICANON | ECHO);
  tio.c_cc[VMIN] = 1;
  tio.c_cc[VTIME] = 0;
  assert (tcsetattr (STDIN_FILENO, TCSANOW, &tio) == 0);
  assert (sigaction (SIGWINCH, &action, NULL) == 0);
  assert (CreateThread (NULL, 0, resize_and_type, NULL, 0, NULL));

  result = 0;
  for (int i = 0; i < ROUNDS; i++)
    {
      ssize_t n;
      while ((n = read (STDIN_FILENO, typed + i, 1)) < 0 && errno == EINTR)
	;
      assert (n == 1);
      if (typed[i] == '.')
	result++;
    }
  /* Make sure that the test has tested something. */
  assert (resized > 0);
  return result;
}
