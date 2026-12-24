pkglib_LTLIBRARIES = mmlua.la
mmlua_la_SOURCES = mmlua.c
mmlua_la_CPPFLAGS = $(PTHREADS_CFLAGS) $(RSRT_CFLAGS) $(JSON_C_CFLAGS) $(LUA_CFLAGS) -I$(top_srcdir)/contrib/luacommon
mmlua_la_LDFLAGS = -module -avoid-version
mmlua_la_LIBADD = ../luacommon/libluacommon.la $(JSON_C_LIBS) $(LUA_LIBS) $(PTHREADS_LIBS) $(DL_LIBS)
