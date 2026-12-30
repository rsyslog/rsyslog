# Convenience library with lua helpers shared by the lua-based modules.
# Not installed: its objects are linked statically into each module.
noinst_LTLIBRARIES = libluacommon.la
libluacommon_la_SOURCES = luacommon.c luacommon.h
libluacommon_la_CPPFLAGS = $(RSRT_CFLAGS) $(JSON_C_CFLAGS) $(LUA_CFLAGS)
libluacommon_la_CFLAGS = -fPIC
