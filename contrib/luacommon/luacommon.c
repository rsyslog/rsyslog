/* SPDX-License-Identifier: Apache-2.0 */

/* luacommon.c
 * Shared lua helpers used by the lua-based modules (mmlua). See
 * luacommon.h for the API.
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
#include "config.h"

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <stdarg.h>
#include <stdint.h>
#include <dlfcn.h>
#include <sys/stat.h>

#include <lua.h>
#include <lualib.h>
#include <lauxlib.h>

#include "rsyslog.h"
#include "errmsg.h"
#include "rainerscript.h"
#include "srUtils.h"  // rs_strerror_r
#include "luacommon.h"

/* Maximum nesting depth honoured when converting between lua tables and JSON.
 * This bounds the C recursion of json_val_to_lua()/lua_val_to_json() so that a
 * self-referencing (cyclic) lua table or an overly deep structure is rejected
 * with an error instead of overflowing the C stack and crashing rsyslogd. */
#define LUACOMMON_MAX_DEPTH 64

/* An array with more than this many elements must have at least half of
 * them set: a table like {[1000000000] = 1} would allocate a huge array. */
#define LUACOMMON_SPARSE_MIN 10

/* Registry key of the metatable (__is_array = true) that json_val_to_lua()
 * sets on arrays, so that an empty one is written back as [] */
#define LUACOMMON_ARRAY_MT "luacommon.array"

/**
 * Tell how the table on top of the stack is written to JSON.
 * @pre Top of the stack is a table.
 * @return the array length (largest key) when all keys are integers >= 1,
 *      the missing ones becoming nulls, with the number of keys in *count;
 *      -1 for an object. An empty table is an object, unless its metatable
 *      has __is_array = true: then it is an empty array (0).
 */
static lua_Integer lua_table_array_len(lua_State *L, lua_Integer *count) {
    lua_Integer len = 0;
    *count = 0;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        // stack: table, key, value
        lua_pop(L, 1);  // drop value
        if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1) {
            lua_pop(L, 1);  // drop key
            return -1;
        }
        lua_Integer k = lua_tointeger(L, -1);
        if (k > len) len = k;
        (*count)++;
    }
    if (len > 0) return len;

    /* Empty tables are treated as empty objects unless a metafield __is_array
     * is present and set to true. */
    int forced_array = 0;
    if (luaL_getmetafield(L, -1, "__is_array") != LUA_TNIL) {
        if (lua_toboolean(L, -1) /* true */) forced_array = 1;
        lua_pop(L, 1);
    }
    return forced_array ? 0 : -1;
}

rsRetVal json_val_to_lua(struct json_object *json_var, lua_State *L, int depth) {
    DEFiRet;

    if (depth > LUACOMMON_MAX_DEPTH) {
        LogMsg(0, RS_RET_INVALID_VAR, LOG_WARNING, "lua: JSON nesting exceeds max depth %d, aborting conversion",
               LUACOMMON_MAX_DEPTH);
        ABORT_FINALIZE(RS_RET_INVALID_VAR);
    }
    /* make sure there is room on the lua stack before we push */
    if (!lua_checkstack(L, 4)) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);

    if (json_var == NULL || json_object_is_type(json_var, json_type_null)) {
        lua_pushnil(L);
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_string)) {
        lua_pushlstring(L, json_object_get_string(json_var), (size_t)json_object_get_string_len(json_var));
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_boolean)) {
        lua_pushboolean(L, json_object_get_boolean(json_var));
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_double)) {
        lua_pushnumber(L, json_object_get_double(json_var));
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_int)) {
        lua_pushinteger(L, json_object_get_int64(json_var));
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_array)) {
        const size_t len = json_object_array_length(json_var);
        lua_newtable(L);
        for (size_t i = 0; i < len; i++) {
            json_object *elem = json_object_array_get_idx(json_var, i);
            rsRetVal elem_ret = json_val_to_lua(elem, L, depth + 1);
            if (elem_ret != RS_RET_OK) ABORT_FINALIZE(elem_ret);
            lua_rawseti(L, -2, i + 1);
        }
        lua_getfield(L, LUA_REGISTRYINDEX, LUACOMMON_ARRAY_MT);
        lua_setmetatable(L, -2);
        FINALIZE;
    }

    if (json_object_is_type(json_var, json_type_object)) {
        struct json_object_iterator it = json_object_iter_begin(json_var);
        struct json_object_iterator it_end = json_object_iter_end(json_var);
        lua_newtable(L);
        while (!json_object_iter_equal(&it, &it_end)) {
            const char *key = json_object_iter_peek_name(&it);
            struct json_object *value = json_object_iter_peek_value(&it);
            lua_pushstring(L, key);
            rsRetVal elem_ret = json_val_to_lua(value, L, depth + 1);
            if (elem_ret != RS_RET_OK) ABORT_FINALIZE(elem_ret);
            lua_settable(L, -3);
            json_object_iter_next(&it);
        }
        FINALIZE;
    }

    /* unsupported conversion */
    DBGPRINTF("lua: cannot convert json type %d to lua\n", json_object_get_type(json_var));
    ABORT_FINALIZE(RS_RET_INVALID_VAR);

finalize_it:
    RETiRet;
}

rsRetVal lua_val_to_json(lua_State *L, struct json_object **out, int depth, char *err, size_t errlen) {
    DEFiRet;

    /* Always define the result so that callers (and our own error path) never
     * act on an uninitialised pointer. On any error we return *out == NULL. */
    *out = NULL;

    if (depth > LUACOMMON_MAX_DEPTH) {
        snprintf(err, errlen, "tables nested deeper than %d levels (cycle?)", LUACOMMON_MAX_DEPTH);
        ABORT_FINALIZE(RS_RET_INVALID_VAR);
    }
    /* make sure there is room on the lua stack for our iteration pushes */
    if (!lua_checkstack(L, 4)) ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);

    int type = lua_type(L, -1);

    if (type == LUA_TTABLE) {
        lua_Integer count;
        lua_Integer array_len = lua_table_array_len(L, &count);
        if (array_len > LUACOMMON_SPARSE_MIN && array_len > 2 * count) {
            snprintf(err, errlen,
                     "sparse array, largest index is " LUA_INTEGER_FMT " for only " LUA_INTEGER_FMT " elements",
                     array_len, count);
            ABORT_FINALIZE(RS_RET_INVALID_VAR);
        }
        if (array_len == -1) {
            /* encode as object */
            CHKmalloc(*out = json_object_new_object());
            lua_pushnil(L);
            while (lua_next(L, -2) != 0) {
                if (lua_type(L, -2) != LUA_TSTRING) {
                    snprintf(err, errlen, "key type is %s, object keys must be strings", luaL_typename(L, -2));
                    ABORT_FINALIZE(RS_RET_INVALID_VAR);
                }
                const char *key = lua_tostring(L, -2);
                struct json_object *value;
                rsRetVal elem_ret = lua_val_to_json(L, &value, depth + 1, err, errlen);
                if (elem_ret != RS_RET_OK) ABORT_FINALIZE(elem_ret);
                json_object_object_add(*out, key, value);
                lua_pop(L, 1);
            }
        } else {
            /* encode as array */
            CHKmalloc(*out = json_object_new_array());
            lua_Integer i;
            for (i = 1; i <= array_len; i++) {
                lua_rawgeti(L, -1, i);
                struct json_object *value;
                rsRetVal elem_ret = lua_val_to_json(L, &value, depth + 1, err, errlen);
                if (elem_ret != RS_RET_OK) ABORT_FINALIZE(elem_ret);
                json_object_array_add(*out, value);
                lua_pop(L, 1);
            }
        }
        FINALIZE;
    }

    if (type == LUA_TSTRING) {
        size_t len;
        const char *str = lua_tolstring(L, -1, &len);
        CHKmalloc(*out = json_object_new_string_len(str, len));
        FINALIZE;
    }

    if (type == LUA_TNUMBER) {
        /* FIXME: invalid numbers, see isinf(), isnan() in see math.h */
        if (lua_isinteger(L, -1)) {
            CHKmalloc(*out = json_object_new_int64(lua_tointeger(L, -1)));
            FINALIZE;
        }
        CHKmalloc(*out = json_object_new_double(lua_tonumber(L, -1)));
        FINALIZE;
    }

    if (type == LUA_TBOOLEAN) {
        CHKmalloc(*out = json_object_new_boolean(lua_toboolean(L, -1)));
        FINALIZE;
    }

    if (type == LUA_TNIL) {
        *out = NULL;
        FINALIZE;
    }

    /* the special rs.null value (a NULL light userdata) encodes as JSON null */
    if (type == LUA_TLIGHTUSERDATA && lua_touserdata(L, -1) == NULL) {
        *out = NULL;
        FINALIZE;
    }

    snprintf(err, errlen, "value type is %s, it cannot be converted", lua_typename(L, type));
    ABORT_FINALIZE(RS_RET_INVALID_VAR);

finalize_it:
    /* free any partially-built object/array so a nested failure does not leak */
    if (iRet != RS_RET_OK && *out != NULL) {
        json_object_put(*out);
        *out = NULL;
    }
    RETiRet;
}

/* Standard lua libraries of the safe env: io and debug are left out, os is
 * reduced below. */
static const luaL_Reg luacommon_safe_libs[] = {
    {"_G", luaopen_base},
    {LUA_LOADLIBNAME, luaopen_package},
    {LUA_COLIBNAME, luaopen_coroutine},
    {LUA_TABLIBNAME, luaopen_table},
    {LUA_STRLIBNAME, luaopen_string},
    {LUA_MATHLIBNAME, luaopen_math},
    {LUA_UTF8LIBNAME, luaopen_utf8},
    {LUA_OSLIBNAME, luaopen_os},
    {NULL, NULL},
};

/* base functions removed: they load code from a file or a string, write to
 * stdout or stderr, or drive the garbage collector */
static const char *const luacommon_unsafe_base[] = {
    "dofile", "loadfile", "load", "print", "collectgarbage", "warn", NULL,
};

/* os functions kept: they only read the clock */
static const char *const luacommon_safe_os[] = {"time", "date", "clock", "difftime", NULL};

void luacommon_open_safe_libs(lua_State *L) {
    for (const luaL_Reg *lib = luacommon_safe_libs; lib->func != NULL; lib++) {
        luaL_requiref(L, lib->name, lib->func, 1);
        lua_pop(L, 1); /* remove the library table left on the stack */
    }
    for (const char *const *name = luacommon_unsafe_base; *name != NULL; name++) {
        lua_pushnil(L);
        lua_setglobal(L, *name);
    }
    /* string.dump() gives the bytecode of a function */
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    /* a new os table, in place of the full one, as global and for require */
    lua_getglobal(L, LUA_OSLIBNAME);
    lua_newtable(L);
    for (const char *const *name = luacommon_safe_os; *name != NULL; name++) {
        lua_getfield(L, -2, *name);
        lua_setfield(L, -2, *name);
    }
    lua_pushvalue(L, -1);
    lua_setglobal(L, LUA_OSLIBNAME);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_insert(L, -2);
    lua_setfield(L, -2, LUA_OSLIBNAME);
    lua_pop(L, 2); /* package.loaded and the full os table */
}

void luacommon_hide_package(lua_State *L) {
    lua_pushnil(L);
    lua_setglobal(L, LUA_LOADLIBNAME);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_pushnil(L);
    lua_setfield(L, -2, LUA_LOADLIBNAME);
    lua_pop(L, 1);
}

/* __newindex of the global table once locked */
static int luacommon_new_global(lua_State *L) {
    /* luaL_error() gives the line of the assignment, which called the
     * metamethod */
    return luaL_error(L, "assignment to undeclared global '%s'", luaL_tolstring(L, 2, NULL));
}

void luacommon_lock_globals(lua_State *L) {
    lua_pushglobaltable(L);
    lua_newtable(L);
    lua_pushcfunction(L, luacommon_new_global);
    lua_setfield(L, -2, "__newindex");
    /* getmetatable(_G) returns false, and setmetatable(_G) fails */
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_pop(L, 1);
}

void luacommon_open_all_libs(lua_State *L) {
    luaL_openlibs(L);
}

/* Expose the special value rs.null to scripts: a lua value that the
 * lua -> rsyslog conversion (lua_val_to_json) encodes as a JSON null. It is
 * implemented as a light userdata wrapping a NULL pointer, reachable from
 * scripts as rs.null. */
static void install_rs_globals(lua_State *L) {
    lua_newtable(L);
    lua_pushlightuserdata(L, NULL);
    lua_setfield(L, -2, "null");
    lua_setglobal(L, "rs");
    /* a plain table: the __name field of a luaL_newmetatable() one would
     * change what tostring() prints for the arrays */
    lua_newtable(L);
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, "__is_array");
    lua_setfield(L, LUA_REGISTRYINDEX, LUACOMMON_ARRAY_MT);
}

/* rs.debug(message): opt-in debug line to the errorfile. The enable flag is
 * tested first, so when off nothing is read and no lock is taken. */
static int luacommon_rs_debug(lua_State *L) {
    luacommon_errfile_t *ef = lua_touserdata(L, lua_upvalueindex(1));
    if (ef == NULL || !ef->debug) return 0;
    luacommon_errfile_write(ef, "%s", luaL_checkstring(L, 1));
    return 0;
}

void luacommon_register_debug(lua_State *L, luacommon_errfile_t *ef) {
    lua_getglobal(L, "rs");
    lua_pushlightuserdata(L, ef);
    lua_pushcclosure(L, luacommon_rs_debug, 1);
    lua_setfield(L, -2, "debug");
    lua_pop(L, 1);
}

void luacommon_errfile_init(luacommon_errfile_t *ef, const char *tag) {
    ef->fd = -1;
    ef->debug = 0;
    ef->tag = tag;
    pthread_mutex_init(&ef->mut, NULL);
}

/* (Re)open the errorfile; path==NULL disables it. Called at config load and
 * on HUP, so that a file rotated by logrotate is reopened. The fd swap is done
 * under the mutex, so concurrent writers are safe. */
void luacommon_errfile_open(luacommon_errfile_t *ef, const char *path) {
    char ebuf[128];
    pthread_mutex_lock(&ef->mut);
    if (ef->fd >= 0) {
        close(ef->fd);
        ef->fd = -1;
    }
    /* "/dev/null" or "" is treated like NULL (the default): errorfile disabled,
     * writes become no-ops -- lets users turn it off without a special case. */
    if (path != NULL && path[0] != '\0' && strcmp(path, "/dev/null") != 0) {
        ef->fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0660);
        if (ef->fd < 0)
            LogError(0, RS_RET_ERR, "%s: cannot open errorfile '%s': %s", ef->tag, path,
                     rs_strerror_r(errno, ebuf, sizeof(ebuf)));
    }
    pthread_mutex_unlock(&ef->mut);
}

/* Append one printf-formatted "<ts> <tag>: <msg>\n" line; no-op when disabled.
 * The fd is only read under the mutex: a HUP may reopen the file while a
 * worker writes. The line is formatted even when the errorfile is disabled;
 * this only happens for a lua error or an enabled rs.debug(). */
int luacommon_errfile_write(luacommon_errfile_t *ef, const char *fmt, ...) {
    char msg[1024];
    char line[1152];
    char ts[32];
    time_t t;
    struct tm tm;
    va_list ap;
    int n, enabled;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    t = time(NULL);
    localtime_r(&t, &tm);
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S%z", &tm);
    n = snprintf(line, sizeof(line), "%s %s: %s\n", ts, ef->tag, msg);
    if (n <= 0) return 0;
    if (n > (int)sizeof(line)) n = sizeof(line);
    pthread_mutex_lock(&ef->mut);
    enabled = ef->fd >= 0;
    if (enabled) {
        ssize_t w = write(ef->fd, line, (size_t)n);
        (void)w;
    }
    pthread_mutex_unlock(&ef->mut);
    return enabled;
}

void luacommon_errfile_destroy(luacommon_errfile_t *ef) {
    if (ef->fd >= 0) {
        close(ef->fd);
        ef->fd = -1;
    }
    pthread_mutex_destroy(&ef->mut);
}

/* Build package.path or package.cpath (`field`) from a list of directories:
 * each directory gives one entry per pattern ("dir/?.lua", ...), in order,
 * and the special element ";;" gives the value the field has when this is
 * called, Lua's compiled default (see luacommon_new_state). No directory, no
 * entry: an empty field finds nothing. */
void luacommon_set_search_path(
    lua_State *L, const char *field, char *const *dirs, int ndirs, const char *const *patterns) {
    luaL_Buffer b;
    const char *def;
    int sep = 0;

    lua_getglobal(L, LUA_LOADLIBNAME);
    lua_getfield(L, -1, field); /* the default, kept on the stack below the buffer */
    def = lua_tostring(L, -1);
    luaL_buffinit(L, &b);
    for (int i = 0; i < ndirs; i++) {
        if (strcmp(dirs[i], LUACOMMON_DEFAULT_PATH) == 0) {
            if (def == NULL || def[0] == '\0') continue;
            if (sep) luaL_addchar(&b, ';');
            luaL_addstring(&b, def);
            sep = 1;
            continue;
        }
        for (const char *const *p = patterns; *p != NULL; p++) {
            if (sep) luaL_addchar(&b, ';');
            luaL_addstring(&b, dirs[i]);
            luaL_addchar(&b, '/');
            luaL_addstring(&b, *p);
            sep = 1;
        }
    }
    luaL_pushresult(&b);
    lua_setfield(L, -3, field);
    lua_pop(L, 2); /* the default and the package table */
}

int luacommon_find_file(const char *name, char *const *dirs, int ndirs, char *out, size_t outlen) {
    struct stat st;

    if (name[0] == '/') {
        if (snprintf(out, outlen, "%s", name) >= (int)outlen) return -1;
        return 0;
    }
    for (int i = 0; i < ndirs; i++) {
        if (strcmp(dirs[i], LUACOMMON_DEFAULT_PATH) == 0) continue;
        if (snprintf(out, outlen, "%s/%s", dirs[i], name) >= (int)outlen) continue;
        if (stat(out, &st) == 0 && S_ISREG(st.st_mode)) return 0;
    }
    return -1;
}

/* Read a whole file into a new buffer. Returns NULL with errno set on
 * failure. */
static char *read_file(const char *path, size_t *len) {
    struct stat st;
    char *buf = NULL;
    size_t got = 0;
    int fd;

    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    if (fstat(fd, &st) != 0) goto fail;
    if ((buf = malloc((size_t)st.st_size + 1)) == NULL) goto fail;
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break; /* the file shrank: keep what was read */
        got += (size_t)r;
    }
    close(fd);
    *len = got;
    return buf;

fail:
    free(buf);
    close(fd);
    return NULL;
}

/* Read `path` into a new source entry. Returns NULL with errno set. */
static luacommon_src_t *src_new(const char *name, const char *path) {
    luacommon_src_t *src;

    if ((src = calloc(1, sizeof(*src))) == NULL) return NULL;
    if ((name != NULL && (src->name = strdup(name)) == NULL) || (src->path = strdup(path)) == NULL ||
        (src->text = read_file(path, &src->len)) == NULL) {
        const int e = errno;
        free(src->name);
        free(src->path);
        free(src);
        errno = e;
        return NULL;
    }
    return src;
}

static void src_free(luacommon_src_t *src) {
    free(src->name);
    free(src->path);
    free(src->text);
    free(src);
}

/* Push the chunk of `src` on top of L, in text mode. The chunk name is
 * "@path", like luaL_loadfile() gives, for the error messages. As
 * luaL_loadfile() does, a UTF-8 BOM and a first line starting with '#' are
 * skipped; the newline stays, so that the line numbers do not change. */
static int src_load(lua_State *L, const luacommon_src_t *src) {
    const char *text = src->text;
    size_t len = src->len;
    int status;

    if (len >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        text += 3;
        len -= 3;
    }
    if (len > 0 && text[0] == '#') {
        const char *const nl = memchr(text, '\n', len);
        const size_t skip = nl != NULL ? (size_t)(nl - text) : len;
        text += skip;
        len -= skip;
    }
    lua_pushfstring(L, "@%s", src->path);
    status = luaL_loadbufferx(L, text, len, lua_tostring(L, -1), "t");
    lua_remove(L, -2); /* the chunk name */
    return status;
}

int luacommon_load_main(lua_State *L, luacommon_cache_t *cache, const char *path) {
    luacommon_src_t *src;
    char ebuf[128];
    int status;

    if (cache != NULL && !cache->recording && cache->main != NULL) return src_load(L, cache->main);
    if ((src = src_new(NULL, path)) == NULL) {
        lua_pushfstring(L, "cannot read '%s': %s", path, rs_strerror_r(errno, ebuf, sizeof(ebuf)));
        return LUA_ERRFILE;
    }
    status = src_load(L, src);
    if (cache != NULL && cache->recording) {
        if (cache->main != NULL) src_free(cache->main);
        cache->main = src;
    } else {
        src_free(src);
    }
    return status;
}

/* Registry key of the cache used by the searcher (light userdata) */
static const char searcher_cache_key = 0;

/* The searcher of require() for lua modules. Upvalue: the package table.
 * Returns the loader and the file name, or a string telling why the module
 * was not found. */
static int luacommon_searcher(lua_State *L) {
    const char *const name = luaL_checkstring(L, 1);
    luacommon_cache_t *cache;
    luacommon_src_t *src;
    const char *path;
    char ebuf[128];
    int status;

    lua_rawgetp(L, LUA_REGISTRYINDEX, &searcher_cache_key);
    cache = lua_touserdata(L, -1);
    lua_pop(L, 1);
    if (cache != NULL && !cache->recording) {
        for (src = cache->mods; src != NULL; src = src->next) {
            if (strcmp(src->name, name) == 0) {
                path = src->path;
                if (src_load(L, src) != LUA_OK) goto load_error;
                lua_pushstring(L, path);
                return 2;
            }
        }
    }
    /* package.searchpath(name, package.path) */
    lua_getfield(L, lua_upvalueindex(1), "searchpath");
    lua_pushvalue(L, 1);
    lua_getfield(L, lua_upvalueindex(1), "path");
    lua_call(L, 2, 2);
    if (lua_isnil(L, -2)) return 1; /* the "no file" list */
    path = lua_tostring(L, -2);
    if ((src = src_new(name, path)) == NULL)
        return luaL_error(L, "error loading module '%s' from file '%s':\n\t%s", name, path,
                          rs_strerror_r(errno, ebuf, sizeof(ebuf)));
    status = src_load(L, src);
    if (cache != NULL && cache->recording) {
        src->next = cache->mods;
        cache->mods = src;
    } else {
        src_free(src);
    }
    if (status != LUA_OK) goto load_error;
    lua_pushstring(L, path);
    return 2;

load_error:
    return luaL_error(L, "error loading module '%s' from file '%s':\n\t%s", name, path, lua_tostring(L, -1));
}

void luacommon_install_searcher(lua_State *L, luacommon_cache_t *cache) {
    lua_pushlightuserdata(L, cache);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &searcher_cache_key);
    lua_getglobal(L, LUA_LOADLIBNAME);
    lua_getfield(L, -1, "searchers");
    lua_pushvalue(L, -2); /* the package table */
    lua_pushcclosure(L, luacommon_searcher, 1);
    lua_rawseti(L, -2, 2); /* searchers[2] is lua's own file searcher */
    lua_pop(L, 2);
}

void luacommon_detach_cache(lua_State *L) {
    lua_pushnil(L);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &searcher_cache_key);
}

void luacommon_cache_free(luacommon_cache_t *cache) {
    luacommon_src_t *src, *next;

    if (cache == NULL) return;
    if (cache->main != NULL) src_free(cache->main);
    for (src = cache->mods; src != NULL; src = next) {
        next = src->next;
        src_free(src);
    }
    free(cache);
}

/* Promote the already-loaded liblua into the process-global symbol scope.
 * rsyslog dlopen()s its modules with RTLD_LOCAL, so liblua -- pulled in as a
 * dependency of this module -- stays private to it. lua C extension modules
 * loaded later through require() (e.g. cjson.so) are by convention NOT linked
 * against liblua and expect the lua_* symbols in the global scope; without this
 * they fail to load ("undefined symbol: lua_checkstack"). We find the liblua
 * already mapped (via a symbol we use ourselves) and re-dlopen it with
 * RTLD_GLOBAL, which promotes its symbols without loading a second copy.
 * Best-effort: on failure lua itself still works, only external C modules stay
 * unavailable. Run once per module. The symbol must be a function in every lua
 * version: luaL_openlibs, for one, is a macro since Lua 5.5. */
static void luacommon_export_lua_symbols(void) {
    Dl_info info;
    if (dladdr((void *)(uintptr_t)luaL_newstate, &info) && info.dli_fname != NULL)
        dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL);
}

lua_State *luacommon_new_state(int lua_safe_env) {
    static pthread_once_t export_once = PTHREAD_ONCE_INIT;
    lua_State *L;

    pthread_once(&export_once, luacommon_export_lua_symbols);
    L = luaL_newstate();
    if (L == NULL) return NULL;
    /* like "lua -E": the package library ignores LUA_PATH and LUA_CPATH from
     * the environment, so that its defaults are the compiled ones */
    lua_pushboolean(L, 1);
    lua_setfield(L, LUA_REGISTRYINDEX, "LUA_NOENV");
    if (lua_safe_env)
        luacommon_open_safe_libs(L);
    else
        luacommon_open_all_libs(L);
    install_rs_globals(L);
    return L;
}
