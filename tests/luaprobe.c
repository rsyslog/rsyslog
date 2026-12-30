/* SPDX-License-Identifier: Apache-2.0 */

/* luaprobe.c -- a minimal lua C extension module for rscript_mmlua_cmodule.sh.
 *
 * Like cjson, lpeg and other real lua C modules, it is deliberately NOT linked
 * against liblua: it imports the lua_* symbols from the process-global symbol
 * scope. It therefore only loads if the mmlua module has promoted liblua
 * into that scope (see luacommon_export_lua_symbols). luaopen_luaprobe returns
 * a table with ping() -> "pong"; the lua_checkstack() call exercises the very
 * symbol that used to fail with "undefined symbol: lua_checkstack".
 *
 * Copyright 2026 Julien Thomas @ ZENETYS
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 */
#include <lua.h>
#include <lauxlib.h>

static int luaprobe_ping(lua_State *L) {
    lua_checkstack(L, 4);
    lua_pushstring(L, "pong");
    return 1;
}

static const luaL_Reg luaprobe_fns[] = {{"ping", luaprobe_ping}, {NULL, NULL}};

int luaopen_luaprobe(lua_State *L) {
    luaL_newlib(L, luaprobe_fns);
    return 1;
}
