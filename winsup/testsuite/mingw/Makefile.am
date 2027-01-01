# Makefile.am for Cygwin testsuite MINGW executables
#
# This file is part of Cygwin.
#
# This software is a copyrighted work licensed under the terms of the
# Cygwin license.  Please consult the file "CYGWIN_LICENSE" for
# details.

# This makefile requires GNU make.

# These are built with the MinGW compiler, so are in a separate Makefile here
# because it's tricky with Automake to use different compilers for the same
# language in the same Makefile.

override CC = @MINGW_CC@
override CXX = @MINGW_CXX@
AM_CPPFLAGS =

noinst_PROGRAMS = cygrun cygload dynload-signal unload-continue singlestep-unload

cygrun_SOURCES = \
	../cygrun.c

cygload_SOURCES = \
	../winsup.api/cygload.cc
cygload_LDFLAGS=-static -Wl,-e,cygloadCRTStartup

dynload_signal_SOURCES = \
	dynload-signal.cc
dynload_signal_LDFLAGS = -static -Wl,-e,dynload_signal_CRTStartup

unload_continue_SOURCES = \
	unload-continue.cc
unload_continue_LDFLAGS = -static -Wl,-e,unload_continue_CRTStartup

singlestep_unload_SOURCES = \
	singlestep-unload.cc
singlestep_unload_LDFLAGS = -static -Wl,-e,singlestep_unload_CRTStartup
