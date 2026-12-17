/* SPDX-License-Identifier: Apache-2.0 */

/* mmlua.c
 * A message-modification action module that runs a user-supplied lua function
 * on each message: the function returned by the luaFile script. It reads and
 * modifies the message through a small "rs" API (rs.get / rs.set / rs.unset),
 * so only the values actually touched are converted between C and lua.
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
#include "rsyslog.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#include <lua.h>
#include <lauxlib.h>

#include "conf.h"
#include "syslogd-types.h"
#include "srUtils.h"
#include "template.h"
#include "module-template.h"
#include "errmsg.h"
#include "parserif.h"
#include "msg.h"
#include "atomic.h"
#include "luacommon.h"

MODULE_TYPE_OUTPUT;
MODULE_TYPE_NOKEEP;
MODULE_CNFNAME("mmlua")

DEF_OMOD_STATIC_DATA;

/* Concurrency & Locking
 * ---------------------
 * pData (instanceData) belongs to the action and is shared by its workers;
 * pWrkrData belongs to a single worker. Each worker owns its Lua state, so
 * a call takes no lock. The states are built from the script sources in
 * pData->cache, read at config load. A HUP loads and checks new sources,
 * swaps them under the write lock of pData->cache_lock and increments
 * pData->gen; a worker that sees a new gen rebuilds its state, reading the
 * sources under the read lock. A built state no longer uses the cache, so
 * the HUP frees the old sources even while a call runs.
 *
 * The errorfile is shared: luacommon serializes its writes and its reopen
 * on HUP with pData->errf.mut.
 */
typedef struct _instanceData {
    char *lua_file; /* required: script returning the function called per message */
    char **lua_path; /* directories for require() and a relative luaFile */
    int lua_path_len;
    char **lua_cpath; /* directories for require() of C modules */
    int lua_cpath_len;
    int lua_safe_env; /* 1: open only the safe lua library subset; 0: full library */
    luacommon_cache_t *cache; /* script sources, read at config load or HUP; NULL if never loaded */
    pthread_rwlock_t cache_lock; /* a HUP replaces the cache while workers build states from it */
    unsigned gen; /* bumped each time a HUP replaces the cache */
    DEF_ATOMIC_HELPER_MUT(mut_gen);
    const char *errorfile; /* file for lua runtime errors, NULL = disabled */
    luacommon_errfile_t errf; /* shared errorfile, guarded by its own mutex */
    int lua_rs_debug; /* enable rs.debug() (writes to errorfile), off by default */
    int reload_on_hup; /* reload the scripts on HUP, on by default */
} instanceData;

typedef struct wrkrInstanceData {
    instanceData *pData;
    lua_State *L; /* this worker's private lua state, NULL if luaFile failed */
    smsg_t *pMsg; /* message currently being processed (for the rs.* API) */
    int fn_ref; /* registry reference to the function returned by luaFile */
    unsigned gen; /* pData->gen when the state was built */
    unsigned nerrors; /* Lua errors not reported yet, without errorfile */
    time_t next_report; /* earliest time of the next report */
} wrkrInstanceData_t;

struct modConfData_s {
    rsconf_t *pConf; /* our overall config object */
};
static modConfData_t *loadModConf = NULL; /* modConf ptr to use for the current load process */
static modConfData_t *runModConf = NULL; /* modConf ptr to use for the current exec process */

/* action (instance) parameters */
static struct cnfparamdescr actpdescr[] = {{"luafile", eCmdHdlrString, CNFPARAM_REQUIRED},
                                           {"luapath", eCmdHdlrArray, 0},
                                           {"luacpath", eCmdHdlrArray, 0},
                                           {"luasafeenv", eCmdHdlrBinary, 0},
                                           {"errorfile", eCmdHdlrString, 0},
                                           {"luarsdebug", eCmdHdlrBinary, 0},
                                           {"reloadonhup", eCmdHdlrBinary, 0}};
static struct cnfparamblk actpblk = {CNFPARAMBLK_VERSION, sizeof(actpdescr) / sizeof(struct cnfparamdescr), actpdescr};

/* ------------------------------------------------------------------------- *
 * the "rs" API exposed to lua scripts (rs.get / rs.set / rs.unset)
 *
 * Each function is registered with the worker's wrkrInstanceData as its single
 * upvalue, so it can reach the message currently being processed. The lua state
 * is per-worker and handles one message at a time, so pMsg is safe to read.
 * ------------------------------------------------------------------------- */

/* Retrieve the worker data stashed as upvalue #1. */
static wrkrInstanceData_t *rs_wrkr(lua_State *L) {
    return (wrkrInstanceData_t *)lua_touserdata(L, lua_upvalueindex(1));
}

/* Strip the leading RainerScript '$' sigil from an rs.* variable name. Every
 * name is written as it would be in a RainerScript expression: "$msg",
 * "$app-name", "$!cee!key", "$.local", "$/global", "$$now" (system properties,
 * double '$'). Returns the name past the '$', or NULL when the sigil is
 * missing. */
static const char *rs_strip_sigil(const char *name) {
    if (name == NULL || name[0] != '$') return NULL;
    return name + 1;
}

/* Classify an already-sigil-stripped name: returns it (scope char first, as
 * msgAddJSON(), msgDelJSON() and JSON property descriptors expect) for a JSON
 * variable ($!x, $.x, $/x), or NULL for a core message property and for a
 * NULL name. */
static const char *rs_settable_name(const char *name) {
    if (name != NULL && (name[0] == '!' || name[0] == '.' || name[0] == '/')) return name;
    return NULL;
}

/* rs.get(name) -> value
 * name: a rsyslog property/variable written with its RainerScript '$' sigil,
 * e.g. "$!src!ip", "$.tmp", "$/cnt", "$msg", "$hostname", "$$now" (system).
 * JSON variables ($!/$./$/) are returned as lua values (string/number/bool/
 * table/nil); other properties are returned as strings. A missing value yields
 * nil. */
static int mmlua_rs_get(lua_State *L) {
    wrkrInstanceData_t *const pWrkrData = rs_wrkr(L);
    const char *const name = luaL_checkstring(L, 1);
    const char *const pname = rs_strip_sigil(name);
    const char *const sname = rs_settable_name(pname);
    smsg_t *const pMsg = pWrkrData->pMsg;
    msgPropDescr_t prop;
    int destruct = 0;

    if (pname == NULL) return luaL_error(L, "rs.get: name '%s' must start with '$' (e.g. \"$msg\", \"$!key\")", name);
    if (pMsg == NULL) {
        lua_pushnil(L);
        return 1;
    }
    if (sname != NULL) {
        /* JSON variable: fill the descriptor here instead of calling
         * msgPropDescrFill(), which goes through propNameToID(): about 50
         * strcasecmp() on the core property names before the test of the
         * JSON prefixes, then a copy of the name. Done once per property
         * at config load, it is too costly here, run for every message.
         * The name points into the lua string, alive during the call. */
        prop.id = sname[0] == '!' ? PROP_CEE : sname[0] == '.' ? PROP_LOCAL_VAR : PROP_GLOBAL_VAR;
        prop.name = (uchar *)sname;
        prop.nameLen = (int)strlen(sname);
    } else {
        if (msgPropDescrFill(&prop, (uchar *)pname, strlen(pname)) != RS_RET_OK) {
            return luaL_error(L, "rs.get: invalid property '%s'", name);
        }
        destruct = 1;
    }

    if (prop.id == PROP_CEE || prop.id == PROP_LOCAL_VAR || prop.id == PROP_GLOBAL_VAR) {
        struct json_object *json = NULL;
        if (msgGetJSONPropJSON(pMsg, &prop, &json) == RS_RET_OK && json != NULL) {
            const int top = lua_gettop(L);
            if (json_val_to_lua(json, L, 0) != RS_RET_OK) {
                lua_settop(L, top);
                lua_pushnil(L);
            }
            json_object_put(json); /* msgGetJSONPropJSON() returns a deep copy we own */
        } else {
            lua_pushnil(L);
        }
    } else {
        /* core / system property: return it as a string */
        uchar *val;
        rs_size_t len = 0;
        unsigned short must_free = 0;
        val = MsgGetProp(pMsg, NULL, &prop, &len, &must_free, NULL);
        if (val == NULL) {
            lua_pushnil(L);
        } else {
            lua_pushlstring(L, (const char *)val, len);
        }
        if (must_free) free(val);
    }

    if (destruct) msgPropDescrDestruct(&prop);
    return 1;
}

/* rs.unset(name): remove a JSON variable ($!/$./$/). */
static int mmlua_rs_unset(lua_State *L) {
    wrkrInstanceData_t *const pWrkrData = rs_wrkr(L);
    const char *const name = luaL_checkstring(L, 1);
    const char *const sname = rs_settable_name(rs_strip_sigil(name));

    if (sname == NULL) return luaL_error(L, "rs.unset: '%s' is not a settable variable ($!/$./$/)", name);
    if (pWrkrData->pMsg != NULL) msgDelJSON(pWrkrData->pMsg, (uchar *)sname);
    return 0;
}

/* rs.set(name, value):
 *  - JSON variable ($!/$./$/): set it to value (converted from lua).
 *    rs.set(name, nil) removes it (same as rs.unset); rs.set(name, rs.null)
 *    sets it to a JSON null (key present, value null -- distinct from removal).
 *  - core message property ($msg, $hostname, $syslogseverity, ...): set it via
 *    rsyslog's own dispatch (MsgSetPropsViaJSON_Object, the path mmexternal
 *    uses; unrecognized names, and a nil/null value, are silently ignored --
 *    a core property cannot be unset).
 *  - bare "$" with a table: set several core properties at once, the table
 *    being { propname = value, ... } (the mmexternal model). */
static int mmlua_rs_set(lua_State *L) {
    wrkrInstanceData_t *const pWrkrData = rs_wrkr(L);
    const char *const name = luaL_checkstring(L, 1);
    const char *const pname = rs_strip_sigil(name);
    const char *const sname = rs_settable_name(pname);
    smsg_t *const pMsg = pWrkrData->pMsg;
    struct json_object *json = NULL;
    struct json_object *wrap;
    char err[128] = "out of memory";

    if (pname == NULL) return luaL_error(L, "rs.set: name '%s' must start with '$' (e.g. \"$msg\", \"$!key\")", name);
    if (pMsg == NULL) return 0;

    /* Handle lua nil first: for a JSON variable it means "remove" (rs.unset);
     * a core property cannot be unset, so it is ignored. This must be decided
     * before the conversion below, since lua nil and rs.null both convert to a
     * NULL json. */
    if (lua_isnoneornil(L, 2)) {
        if (sname != NULL) msgDelJSON(pMsg, (uchar *)sname);
        return 0;
    }

    lua_settop(L, 2); /* value is now on top of the stack for the conversion */
    if (lua_val_to_json(L, &json, 0, err, sizeof(err)) != RS_RET_OK) {
        return luaL_error(L, "rs.set: '%s': %s", name, err);
    }

    if (sname != NULL) {
        /* JSON variable: msgAddJSON() takes ownership and replaces any existing
         * value (force_reset=1, sharedReference=0). A NULL json (the rs.null
         * value) is stored as a JSON null. */
        msgAddJSON(pMsg, (uchar *)sname, json, 1, 0);
        return 0;
    }

    /* Core message property: hand a { name: value } object to rsyslog's own
     * dispatch (MsgSetPropsViaJSON_Object), which consumes/frees it -- so the
     * per-property setters (PRI/facility/severity, prop_t, ...) stay in one
     * place. An unrecognized name, or a null value (rs.null), is silently
     * ignored -- the dispatch skips a null (a core property cannot be null). */
    if (pname[0] == '\0') {
        /* rs.set("$", { prop = value, ... }): the table already is the
         * { name: value } object the dispatch wants, so hand it over as-is. */
        if (!json_object_is_type(json, json_type_object)) {
            json_object_put(json);
            return luaL_error(L, "rs.set: \"$\" expects a table of core properties");
        }
        MsgSetPropsViaJSON_Object(pMsg, json); /* consumes json */
        return 0;
    }
    if ((wrap = json_object_new_object()) == NULL) {
        json_object_put(json);
        return luaL_error(L, "rs.set: out of memory");
    }
    json_object_object_add(wrap, pname, json); /* wrap now owns json */
    MsgSetPropsViaJSON_Object(pMsg, wrap);
    return 0;
}

/* Register rs.get/rs.set/rs.unset into the already-existing global "rs" table
 * (created by luacommon_new_state, which also exposes rs.null). Each closure
 * carries pWrkrData as upvalue #1. */
static void mmlua_register_rs_api(lua_State *L, wrkrInstanceData_t *pWrkrData) {
    lua_getglobal(L, "rs"); /* the rs table from luacommon */
    lua_pushlightuserdata(L, pWrkrData);
    lua_pushcclosure(L, mmlua_rs_get, 1);
    lua_setfield(L, -2, "get");
    lua_pushlightuserdata(L, pWrkrData);
    lua_pushcclosure(L, mmlua_rs_set, 1);
    lua_setfield(L, -2, "set");
    lua_pushlightuserdata(L, pWrkrData);
    lua_pushcclosure(L, mmlua_rs_unset, 1);
    lua_setfield(L, -2, "unset");
    lua_pop(L, 1); /* pop the rs table */
}

/* ------------------------------------------------------------------------- */

static const char *const lua_patterns[] = {"?.lua", "?/init.lua", NULL};
static const char *const lua_cpatterns[] = {"?.so", NULL};

/* Build a lua state for pWrkrData: libraries, rs API, search paths, then
 * run luaFile, which must return the function called for each message. On
 * success pWrkrData->L and fn_ref are set. On failure the state is closed, L
 * is left NULL and the reason is written to err.
 * Used at config load to check the script, with a worker data that has no
 * message and a recording cache, then for each worker, with the cache
 * filled by the check: the workers do not read the files again. */
static rsRetVal mmlua_build_state(wrkrInstanceData_t *const pWrkrData,
                                  luacommon_cache_t *const cache,
                                  char *const err,
                                  const size_t errlen) {
    instanceData *const pData = pWrkrData->pData;
    const int cached = cache != NULL && !cache->recording && cache->main != NULL;
    char path[MAXFNAME];
    lua_State *L;
    DEFiRet;

    pWrkrData->L = NULL;
    pWrkrData->fn_ref = LUA_NOREF;
    if ((L = luacommon_new_state(pData->lua_safe_env)) == NULL) {
        snprintf(err, errlen, "could not create a lua state");
        ABORT_FINALIZE(RS_RET_OUT_OF_MEMORY);
    }
    /* the rs API first, so that the scripts can use it at load time */
    mmlua_register_rs_api(L, pWrkrData);
    luacommon_register_debug(L, &pData->errf);
    luacommon_set_search_path(L, "path", pData->lua_path, pData->lua_path_len, lua_patterns);
    luacommon_set_search_path(L, "cpath", pData->lua_cpath, pData->lua_cpath_len, lua_cpatterns);
    luacommon_install_searcher(L, cache);
    if (pData->lua_safe_env) luacommon_hide_package(L);

    if (cached) {
        snprintf(path, sizeof(path), "%s", cache->main->path);
    } else if (luacommon_find_file(pData->lua_file, pData->lua_path, pData->lua_path_len, path, sizeof(path)) != 0) {
        snprintf(err, errlen, "luaFile '%s' not found in luaPath", pData->lua_file);
        ABORT_FINALIZE(RS_RET_FILE_NOT_FOUND);
    }
    /* text mode: a precompiled (bytecode) chunk is refused */
    if (luacommon_load_main(L, cache, path) != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
        snprintf(err, errlen, "cannot load luaFile '%s': %s", path, lua_tostring(L, -1));
        ABORT_FINALIZE(RS_RET_ERR);
    }
    if (!lua_isfunction(L, -1)) {
        snprintf(err, errlen, "luaFile '%s' returned a %s, not a function", path, luaL_typename(L, -1));
        ABORT_FINALIZE(RS_RET_ERR);
    }
    pWrkrData->fn_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_settop(L, 0);
    /* a HUP may free the cache while a call runs */
    luacommon_detach_cache(L);
    /* a global created by the function is most often a forgotten "local" */
    if (pData->lua_safe_env) luacommon_lock_globals(L);
    pWrkrData->L = L;

finalize_it:
    if (iRet != RS_RET_OK && L != NULL) lua_close(L);
    RETiRet;
}

/* Check luaFile by building a state, as a worker would, and return the
 * sources it loaded, for the workers. Run at config load, so that an error
 * shows in a config check (rsyslogd -N1) and at startup, and on HUP, before
 * the new sources replace the old ones. Returns NULL with the reason in err
 * when the script fails. */
static luacommon_cache_t *mmlua_load_sources(instanceData *const pData, char *const err, const size_t errlen) {
    wrkrInstanceData_t wrkr = {.pData = pData};
    luacommon_cache_t *cache;

    if ((cache = calloc(1, sizeof(*cache))) == NULL) {
        snprintf(err, errlen, "out of memory");
        return NULL;
    }
    cache->recording = 1;
    if (mmlua_build_state(&wrkr, cache, err, errlen) != RS_RET_OK) {
        luacommon_cache_free(cache);
        return NULL;
    }
    lua_close(wrkr.L);
    cache->recording = 0;
    return cache;
}

/* Build the worker's state from the current sources, and note which ones. */
static void mmlua_build_wrkr_state(wrkrInstanceData_t *const pWrkrData) {
    instanceData *const pData = pWrkrData->pData;
    char err[2048];
    rsRetVal r;

    pthread_rwlock_rdlock(&pData->cache_lock);
    pWrkrData->gen = ATOMIC_LOAD_32BIT_unsigned(&pData->gen, &pData->mut_gen);
    if (pData->cache == NULL) {
        /* without sources, the state would read files that were not checked */
        pWrkrData->L = NULL;
        snprintf(err, sizeof(err), "the scripts failed their check at config load: fix them, then %s",
                 pData->reload_on_hup ? "send HUP or restart rsyslog" : "restart rsyslog");
        r = RS_RET_ERR;
    } else {
        r = mmlua_build_state(pWrkrData, pData->cache, err, sizeof(err));
    }
    pthread_rwlock_unlock(&pData->cache_lock);
    if (r != RS_RET_OK) LogError(0, RS_RET_ERR, "mmlua: %s", err);
}

BEGINbeginCnfLoad
    CODESTARTbeginCnfLoad;
    loadModConf = pModConf;
    pModConf->pConf = pConf;
ENDbeginCnfLoad

BEGINendCnfLoad
    CODESTARTendCnfLoad;
ENDendCnfLoad

BEGINcheckCnf
    CODESTARTcheckCnf;
ENDcheckCnf

BEGINactivateCnf
    CODESTARTactivateCnf;
    runModConf = pModConf;
ENDactivateCnf

BEGINfreeCnf
    CODESTARTfreeCnf;
ENDfreeCnf


BEGINcreateInstance
    CODESTARTcreateInstance;
    luacommon_errfile_init(&pData->errf, "mmlua");
    pthread_rwlock_init(&pData->cache_lock, NULL);
    INIT_ATOMIC_HELPER_MUT(pData->mut_gen);
ENDcreateInstance

/* Without errorfile, a Lua error leaves no trace but $parsesuccess: the
 * worker logs how many errors it had, with the latest one, at the first
 * error then at most once per interval. Per worker, so no lock. */
#define MMLUA_REPORT_INTERVAL 60

static void mmlua_report_error(wrkrInstanceData_t *const pWrkrData, const char *const err) {
    const time_t now = time(NULL);

    pWrkrData->nerrors++;
    if (now < pWrkrData->next_report) return;
    LogError(0, RS_RET_ERR,
             "mmlua: '%s': Lua errors since the previous report: %u, latest: %s; set errorFile to log them all",
             pWrkrData->pData->lua_file, pWrkrData->nerrors, err);
    pWrkrData->nerrors = 0;
    pWrkrData->next_report = now + MMLUA_REPORT_INTERVAL;
}

BEGINcreateWrkrInstance
    CODESTARTcreateWrkrInstance;
    /* each worker gets its own lua_State (a lua_State is not thread-safe) */
    mmlua_build_wrkr_state(pWrkrData);
ENDcreateWrkrInstance


BEGINisCompatibleWithFeature
    CODESTARTisCompatibleWithFeature;
ENDisCompatibleWithFeature


BEGINfreeInstance
    CODESTARTfreeInstance;
    luacommon_errfile_destroy(&pData->errf);
    luacommon_cache_free(pData->cache);
    pthread_rwlock_destroy(&pData->cache_lock);
    DESTROY_ATOMIC_HELPER_MUT(pData->mut_gen);
    free(pData->lua_file);
    for (int i = 0; i < pData->lua_path_len; i++) free(pData->lua_path[i]);
    free(pData->lua_path);
    for (int i = 0; i < pData->lua_cpath_len; i++) free(pData->lua_cpath[i]);
    free(pData->lua_cpath);
    free((void *)pData->errorfile);
ENDfreeInstance

BEGINfreeWrkrInstance
    CODESTARTfreeWrkrInstance;
    if (pWrkrData->nerrors > 0)
        LogError(0, RS_RET_ERR, "mmlua: '%s': Lua errors since the previous report: %u; set errorFile to log them all",
                 pWrkrData->pData->lua_file, pWrkrData->nerrors);
    if (pWrkrData->L != NULL) lua_close(pWrkrData->L);
ENDfreeWrkrInstance


static inline void setInstParamDefaults(instanceData *pData) {
    pData->lua_file = NULL;
    pData->lua_path = NULL;
    pData->lua_path_len = 0;
    pData->lua_cpath = NULL;
    pData->lua_cpath_len = 0;
    pData->lua_safe_env = 1;
    pData->cache = NULL;
    pData->errorfile = NULL;
    pData->lua_rs_debug = 0;
    pData->reload_on_hup = 1;
}

/* Copy a luaPath or luaCPath array. An element is a directory, or ";;" for
 * Lua's default. The ';' and '?' of a directory would break the search path
 * syntax, so they are refused. */
static rsRetVal mmlua_get_dirs(const char *param, struct cnfarray *ar, char ***pdirs, int *plen) {
    char **dirs;
    DEFiRet;

    CHKmalloc(dirs = calloc(ar->nmemb, sizeof(char *)));
    *pdirs = dirs;
    for (int i = 0; i < ar->nmemb; i++) {
        CHKmalloc(dirs[i] = es_str2cstr(ar->arr[i], NULL));
        *plen = i + 1;
        if (strcmp(dirs[i], LUACOMMON_DEFAULT_PATH) != 0 && (dirs[i][0] == '\0' || strpbrk(dirs[i], ";?") != NULL)) {
            parser_errmsg("mmlua: %s: invalid directory '%s'", param, dirs[i]);
            ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
        }
    }
finalize_it:
    RETiRet;
}

BEGINnewActInst
    struct cnfparamvals *pvals;
    char err[2048];
    int i;
    CODESTARTnewActInst;
    DBGPRINTF("newActInst (mmlua)\n");
    if ((pvals = nvlstGetParams(lst, &actpblk, NULL)) == NULL) {
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }

    CODE_STD_STRING_REQUESTnewActInst(1);
    CHKiRet(OMSRsetEntry(*ppOMSR, 0, NULL, OMSR_TPL_AS_MSG));
    CHKiRet(createInstance(&pData));
    setInstParamDefaults(pData);

    for (i = 0; i < actpblk.nParams; ++i) {
        if (!pvals[i].bUsed) continue;
        if (!strcmp(actpblk.descr[i].name, "luafile")) {
            CHKmalloc(pData->lua_file = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "luapath")) {
            CHKiRet(mmlua_get_dirs("luaPath", pvals[i].val.d.ar, &pData->lua_path, &pData->lua_path_len));
        } else if (!strcmp(actpblk.descr[i].name, "luacpath")) {
            CHKiRet(mmlua_get_dirs("luaCPath", pvals[i].val.d.ar, &pData->lua_cpath, &pData->lua_cpath_len));
        } else if (!strcmp(actpblk.descr[i].name, "luasafeenv")) {
            pData->lua_safe_env = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "errorfile")) {
            CHKmalloc(pData->errorfile = es_str2cstr(pvals[i].val.d.estr, NULL));
        } else if (!strcmp(actpblk.descr[i].name, "luarsdebug")) {
            pData->lua_rs_debug = (int)pvals[i].val.d.n;
        } else if (!strcmp(actpblk.descr[i].name, "reloadonhup")) {
            pData->reload_on_hup = (int)pvals[i].val.d.n;
        } else {
            dbgprintf("mmlua: program error, non-handled param '%s'\n", actpblk.descr[i].name);
        }
    }

    if (pData->lua_file == NULL || pData->lua_file[0] == '\0') {
        parser_errmsg("mmlua: mandatory parameter 'luaFile' is missing or empty");
        ABORT_FINALIZE(RS_RET_MISSING_CNFPARAMS);
    }
    if (pData->lua_file[0] != '/' && pData->lua_path == NULL) {
        parser_errmsg("mmlua: luaFile '%s' is a relative path: set luaPath or give an absolute path", pData->lua_file);
        ABORT_FINALIZE(RS_RET_INVALID_PARAMS);
    }
    luacommon_errfile_open(&pData->errf, pData->errorfile);
    pData->errf.debug = pData->lua_rs_debug;
    if (pData->lua_rs_debug && pData->errf.fd < 0)
        parser_warnmsg("mmlua: luaRsDebug is on but there is no errorFile: rs.debug() does nothing");
    /* the action is kept when the script fails: every message gets FAIL */
    if ((pData->cache = mmlua_load_sources(pData, err, sizeof(err))) == NULL) LogError(0, RS_RET_ERR, "mmlua: %s", err);

    CODE_STD_FINALIZERnewActInst;
    cnfparamvalsDestruct(pvals, &actpblk);
ENDnewActInst


BEGINdbgPrintInstInfo
    CODESTARTdbgPrintInstInfo;
ENDdbgPrintInstInfo


/* Reopen the errorfile, so that a file rotated by logrotate is followed,
 * and reload the scripts unless reloadOnHUP is off: the new sources replace
 * the old ones only when they load, then each worker rebuilds its state at
 * its next message. */
BEGINdoHUP
    luacommon_cache_t *cache, *old;
    char err[2048];
    CODESTARTdoHUP;
    luacommon_errfile_open(&pData->errf, pData->errorfile);
    if (!pData->reload_on_hup) FINALIZE;
    if ((cache = mmlua_load_sources(pData, err, sizeof(err))) == NULL) {
        LogError(0, RS_RET_ERR, "mmlua: %s; HUP: the scripts are not reloaded", err);
        FINALIZE;
    }
    pthread_rwlock_wrlock(&pData->cache_lock);
    old = pData->cache;
    pData->cache = cache;
    ATOMIC_INC(&pData->gen, &pData->mut_gen);
    pthread_rwlock_unlock(&pData->cache_lock);
    luacommon_cache_free(old);
finalize_it:
ENDdoHUP


BEGINtryResume
    CODESTARTtryResume;
ENDtryResume


BEGINdoAction_NoStrings
    smsg_t **ppMsg = (smsg_t **)pMsgData;
    smsg_t *pMsg = ppMsg[0];
    instanceData *const pData = pWrkrData->pData;
    const char *const file = pData->lua_file;
    lua_State *L;
    int ok = 0;
    CODESTARTdoAction;

    /* a HUP reloaded the scripts: rebuild the state from the new sources */
    if (ATOMIC_LOAD_32BIT_unsigned(&pData->gen, &pData->mut_gen) != pWrkrData->gen) {
        if (pWrkrData->L != NULL) lua_close(pWrkrData->L);
        mmlua_build_wrkr_state(pWrkrData);
    }
    L = pWrkrData->L;

    /* luaFile failed to load (already logged once at init): leave the
     * message as-is, but report a failure */
    if (L != NULL) {
        /* publish the current message for the rs.* API, then call the function */
        pWrkrData->pMsg = pMsg;
        lua_rawgeti(L, LUA_REGISTRYINDEX, pWrkrData->fn_ref);
        if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
            if (!luacommon_errfile_write(&pData->errf, "error running '%s': %s", file, lua_tostring(L, -1)))
                mmlua_report_error(pWrkrData, lua_tostring(L, -1));
            DBGPRINTF("mmlua: error running '%s': %s\n", file, lua_tostring(L, -1));
        } else {
            /* success, unless the function explicitly returned false */
            ok = !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
        }
        pWrkrData->pMsg = NULL;
        lua_settop(L, 0); /* drop the result / error, keep the state clean */
    }
    MsgSetParseSuccess(pMsg, ok);
ENDdoAction


NO_LEGACY_CONF_parseSelectorAct


    BEGINmodExit CODESTARTmodExit;
ENDmodExit


BEGINqueryEtryPt
    CODESTARTqueryEtryPt;
    CODEqueryEtryPt_STD_OMOD_QUERIES;
    CODEqueryEtryPt_STD_OMOD8_QUERIES;
    CODEqueryEtryPt_STD_CONF2_OMOD_QUERIES;
    CODEqueryEtryPt_STD_CONF2_QUERIES;
    CODEqueryEtryPt_doHUP;
ENDqueryEtryPt


BEGINmodInit()
    CODESTARTmodInit;
    *ipIFVersProvided = CURR_MOD_IF_VERSION; /* we only support the current interface specification */
    CODEmodInit_QueryRegCFSLineHdlr DBGPRINTF("mmlua: module compiled with rsyslog version %s.\n", VERSION);
ENDmodInit
