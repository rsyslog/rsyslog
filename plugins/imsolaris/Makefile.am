pkglib_LTLIBRARIES = imsolaris.la

imsolaris_la_SOURCES = imsolaris.c solaris_backend.c solaris_backend.h imsolaris.h
imsolaris_la_CPPFLAGS = -I$(top_srcdir) $(PTHREADS_CFLAGS) $(RSRT_CFLAGS)
imsolaris_la_LDFLAGS = -module -avoid-version
imsolaris_la_LIBADD = -ldoor -lpthread
