pkglib_LTLIBRARIES = omhiredis.la
omhiredis_la_SOURCES = omhiredis.c
omhiredis_la_CPPFLAGS =  $(RSRT_CFLAGS) $(PTHREADS_CFLAGS) $(HIREDIS_CFLAGS) $(HIREDIS_SSL_CFLAGS) $(REDIS_OPENSSL_CFLAGS)
omhiredis_la_LDFLAGS = -module -avoid-version
omhiredis_la_LIBADD = $(HIREDIS_LIBS) $(HIREDIS_SSL_LIBS) $(REDIS_OPENSSL_LIBS)

EXTRA_DIST = 
