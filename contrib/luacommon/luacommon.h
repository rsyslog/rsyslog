/* SPDX-License-Identifier: Apache-2.0 */

/* luacommon.h
 * Shared lua helpers used by the lua-based modules (mmlua): value
 * conversion between rsyslog/JSON and lua, a reduced standard-library
 * opener (not a sandbox), and per-state setup helpers.
 *
 * Callers must include "rsyslog.h" (for rsRetVal) before this header.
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
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#ifndef INCLUDED_LUACOMMON_H
#define INCLUDED_LUACOMMON_H

#include <lua.h>
#include <pthread.h>

struct json_object;

/* Convert a JSON value to a lua value pushed on top of L's stack. An array
 * gets a metatable with __is_array = true when L was created by
 * luacommon_new_state(). `depth` guards against unbounded C recursion
 * (cycles / very deep trees); callers pass 0. */
rsRetVal json_val_to_lua(struct json_object *json_var, lua_State *L, int depth);

/* Convert the lua value on top of L's stack to a newly-allocated JSON object
 * returned in *out (NULL for lua nil or the special rs.null value). On error
 * *out is always NULL and the reason is written to err, unless it is a
 * memory allocation failure. `depth` guards recursion; callers pass 0. */
rsRetVal lua_val_to_json(lua_State *L, struct json_object **out, int depth, char *err, size_t errlen);

/* Open the safe subset of the lua standard library into L: no io and no
 * debug, an os reduced to the clock functions, and no base functions that
 * load code (dofile, loadfile, load), print or drive the garbage collector,
 * nor string.dump. */
void luacommon_open_safe_libs(lua_State *L);

/* Remove the package table from the globals and from package.loaded, once
 * package.path and package.cpath are set: require() keeps working, since it
 * reaches the table through its upvalue. */
void luacommon_hide_package(lua_State *L);

/* Make creating a new global an error, once the scripts are loaded: the
 * existing globals can still be read and changed, and reading an unknown
 * one still gives nil. The metatable of the global table is protected. */
void luacommon_lock_globals(lua_State *L);

/* Open the full, unrestricted lua standard library into L. */
void luacommon_open_all_libs(lua_State *L);

/* The element of a directory list that stands for Lua's default search path,
 * like ";;" in the LUA_PATH environment variable. */
#define LUACOMMON_DEFAULT_PATH ";;"

/* Set package.path or package.cpath (`field`) from the directories `dirs`,
 * each giving one entry per pattern of the NULL-terminated `patterns` (e.g.
 * "?.lua", "?/init.lua"). LUACOMMON_DEFAULT_PATH gives Lua's default. */
void luacommon_set_search_path(
    lua_State *L, const char *field, char *const *dirs, int ndirs, const char *const *patterns);

/* Find a script: an absolute `name` is used as is, a relative one is the
 * first regular file `dir/name` of `dirs` (LUACOMMON_DEFAULT_PATH skipped).
 * Writes the path to `out`; returns 0, or -1 when not found. */
int luacommon_find_file(const char *name, char *const *dirs, int ndirs, char *out, size_t outlen);

/* Sources of the scripts of a lua state: the main script and the lua modules
 * it requires while it loads. Filled once, with `recording` set, by a state
 * built in a single thread; then read-only, so that the states built later
 * run the same code without reading the files again. */
typedef struct luacommon_src {
    char *name; /* module name, NULL for the main script */
    char *path; /* the file it was read from */
    char *text;
    size_t len;
    struct luacommon_src *next;
} luacommon_src_t;

typedef struct luacommon_cache {
    luacommon_src_t *main; /* the main script */
    luacommon_src_t *mods; /* the lua modules */
    int recording; /* read the files and keep their sources */
} luacommon_cache_t;

/* Push the main script `path` as a chunk on top of L, in text mode: from
 * the cache when it holds it, else from the file, kept when the cache is
 * recording. `cache` may be NULL. Returns a lua status (LUA_OK), with the
 * error message on the stack on failure. */
int luacommon_load_main(lua_State *L, luacommon_cache_t *cache, const char *path);

/* Replace the lua file searcher of require() by one that loads a module
 * from the cache when it holds it, else from the file found in package.path,
 * kept when the cache is recording; always in text mode. `cache` may be NULL.
 * Call it once package.path is set. */
void luacommon_install_searcher(lua_State *L, luacommon_cache_t *cache);

/* Stop the searcher of L from using its cache: later require() calls read
 * the files. Call it once the scripts are loaded, so that the cache can be
 * freed while L lives. */
void luacommon_detach_cache(lua_State *L);

/* Free the sources of the cache, and the cache itself. */
void luacommon_cache_free(luacommon_cache_t *cache);

/* Build a new lua state with the standard libraries and the global "rs"
 * table (exposing rs.null, a special value encoded as JSON null on
 * conversion). The caller adds its own rs functions, then loads its scripts,
 * so that they can use them at load time. When `lua_safe_env` is non-zero
 * only the safe library subset is opened (see luacommon_open_safe_libs());
 * when zero the full standard library is opened. package.path and package.cpath hold Lua's
 * compiled defaults: the environment is ignored. Returns NULL on allocation
 * failure. */
lua_State *luacommon_new_state(int lua_safe_env);

/* Append-only errorfile shared by a module's lua workers, guarded by a mutex
 * (writes are rare). fd == -1 means disabled: writes are no-ops. The mutex
 * spans init..destroy and guards the fd, which a HUP may reopen while a
 * worker writes. `tag` (module name) is prefixed on each line. */
typedef struct luacommon_errfile {
    int fd;
    int debug; /* rs.debug() enabled? (set from the module's rs_debug option) */
    const char *tag;
    pthread_mutex_t mut;
} luacommon_errfile_t;

void luacommon_errfile_init(luacommon_errfile_t *ef, const char *tag);
void luacommon_errfile_open(luacommon_errfile_t *ef, const char *path);
/* Returns 0 when the errorfile is disabled: the line went nowhere. */
int luacommon_errfile_write(luacommon_errfile_t *ef, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void luacommon_errfile_destroy(luacommon_errfile_t *ef);

/* Register rs.debug(message) into the "rs" table, writing to `ef` when
 * ef->debug is set (else a no-op that takes no lock). */
void luacommon_register_debug(lua_State *L, luacommon_errfile_t *ef);

#endif /* INCLUDED_LUACOMMON_H */
