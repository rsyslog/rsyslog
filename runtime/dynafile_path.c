/* SPDX-License-Identifier: Apache-2.0 */
/* dynafile_path.c
 * Lexical path containment checks for template-generated file names.
 *
 * These helpers were extracted from omfile so that every output that
 * writes to a file whose name is rendered from a template (omfile
 * dynaFile, omelasticsearch dynErrorFile) applies the same rules.
 *
 * Copyright 2026 Adiscon GmbH.
 *
 * This file is part of rsyslog.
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

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rsyslog.h"
#include "template.h"
#include "unicode-helper.h"
#include "dynafile_path.h"

typedef struct pathComponent_s {
    const char *ptr;
    size_t len;
} pathComponent_t;

int dynafilePathIsMeaningfulBase(const uchar *const path) {
    return path != NULL && path[0] != '\0' && ustrcmp(path, (uchar *)".");
}

static int pathStartsWithParentRef(const uchar *const path) {
    return path[0] == '.' && path[1] == '.' && (path[2] == '\0' || path[2] == '/');
}

/**
 * @brief Normalize a path syntactically without touching the filesystem.
 *
 * Callers may create missing directories and files, so realpath(3) cannot be
 * used here. This helper removes duplicate separators and "." components, and
 * resolves standalone ".." path components lexically. Relative paths that still
 * escape above their starting point keep leading ".." components so callers can
 * reject them.
 *
 * @param path Path string to normalize.
 * @param ppNorm Receives a newly allocated normalized path on success.
 * @return RS_RET_OK on success, RS_RET_OUT_OF_MEMORY on allocation failure.
 */
rsRetVal dynafilePathNormalize(const uchar *const path, uchar **const ppNorm) {
    pathComponent_t *components = NULL;
    uchar *norm = NULL;
    const char *pszPath;
    const char *p;
    const char *start;
    uchar *dst;
    size_t lenPath;
    size_t maxComponents;
    size_t nComponents = 0;
    size_t lenComponent;
    size_t lenNorm;
    size_t i;
    int isAbsolute;
    DEFiRet;

    assert(path != NULL);
    assert(ppNorm != NULL);

    pszPath = (const char *)path;
    lenPath = strlen(pszPath);
    maxComponents = lenPath / 2 + 2;
    isAbsolute = pszPath[0] == '/';

    CHKmalloc(components = calloc(maxComponents, sizeof(pathComponent_t)));

    p = pszPath;
    while (*p != '\0') {
        while (*p == '/') {
            ++p;
        }
        start = p;
        while (*p != '\0' && *p != '/') {
            ++p;
        }
        lenComponent = (size_t)(p - start);

        if (lenComponent == 0 || (lenComponent == 1 && start[0] == '.')) {
            continue;
        }
        if (lenComponent == 2 && start[0] == '.' && start[1] == '.') {
            if (nComponents > 0 &&
                !(components[nComponents - 1].len == 2 && components[nComponents - 1].ptr[0] == '.' &&
                  components[nComponents - 1].ptr[1] == '.')) {
                --nComponents;
            } else if (!isAbsolute) {
                components[nComponents].ptr = start;
                components[nComponents].len = lenComponent;
                ++nComponents;
            }
            continue;
        }

        components[nComponents].ptr = start;
        components[nComponents].len = lenComponent;
        ++nComponents;
    }

    if (nComponents == 0) {
        CHKmalloc(norm = (uchar *)strdup(isAbsolute ? "/" : "."));
        FINALIZE;
    }

    lenNorm = isAbsolute ? 1 : 0;
    for (i = 0; i < nComponents; ++i) {
        lenNorm += components[i].len;
        if (i > 0) {
            ++lenNorm;
        }
    }

    CHKmalloc(norm = malloc(lenNorm + 1));
    dst = norm;
    if (isAbsolute) {
        *dst++ = '/';
    }
    for (i = 0; i < nComponents; ++i) {
        if (i > 0) {
            *dst++ = '/';
        }
        memcpy(dst, components[i].ptr, components[i].len);
        dst += components[i].len;
    }
    *dst = '\0';

finalize_it:
    free(components);
    if (iRet == RS_RET_OK) {
        *ppNorm = norm;
    } else {
        free(norm);
    }
    RETiRet;
}

static int normalizedPathIsBelowBase(const uchar *const normPath, const uchar *const normBase) {
    const size_t lenBase = ustrlen(normBase);

    if (!ustrcmp(normBase, (uchar *)"/")) {
        return normPath[0] == '/';
    }
    /* The base directory itself is never a valid file name. */
    return !strncmp((const char *)normPath, (const char *)normBase, lenBase) && normPath[lenBase] == '/';
}

/**
 * @brief Check whether the process working directory is the filesystem root.
 *
 * A buffer of two bytes holds exactly "/". Any longer working directory makes
 * getcwd(3) fail with ERANGE, so no full path needs to be retrieved. Other
 * failures are treated as "not root"; the open then fails or succeeds exactly
 * as it did before this check existed.
 *
 * @return nonzero if the working directory is "/", 0 otherwise.
 */
static int workDirIsFilesystemRoot(void) {
    char cwd[2];

    return getcwd(cwd, sizeof(cwd)) != NULL && cwd[0] == '/' && cwd[1] == '\0';
}

/**
 * @brief Derive the immutable base directory from a dynafile template.
 *
 * The trusted part of a dynafile template is the contiguous run of constant
 * template entries before the first property field. The last slash in that
 * trusted prefix defines the directory base that rendered file names may not
 * escape. For example, `/var/log/%HOSTNAME%/%APP-NAME%.log` derives `/var/log`.
 *
 * Templates backed by string generators or subtree output are intentionally not
 * inspected; in those cases runtime validation falls back to rejecting absolute
 * paths and leading parent traversal.
 *
 * @param pTpl Resolved dynafile template.
 * @param ppBase Receives the newly allocated normalized base, or NULL if the
 *        template has no meaningful fixed leading directory.
 * @return RS_RET_OK on success, RS_RET_OUT_OF_MEMORY on allocation failure.
 */
rsRetVal dynafilePathDeriveBase(const struct template *const pTpl, uchar **const ppBase) {
    const struct templateEntry *entry;
    uchar *prefix = NULL;
    uchar *base = NULL;
    uchar *normBase = NULL;
    uchar *lastSlash;
    size_t prefixLen = 0;
    size_t baseLen;
    uchar *dst;
    DEFiRet;

    assert(ppBase != NULL);

    *ppBase = NULL;

    if (pTpl == NULL || pTpl->pStrgen != NULL || pTpl->bHaveSubtree) {
        FINALIZE;
    }

    /* Only constants before the first field are trusted as admin-authored path. */
    for (entry = pTpl->pEntryRoot; entry != NULL && entry->eEntryType == CONSTANT; entry = entry->pNext) {
        prefixLen += (size_t)entry->data.constant.iLenConstant;
    }
    if (prefixLen == 0) {
        FINALIZE;
    }

    CHKmalloc(prefix = malloc(prefixLen + 1));
    dst = prefix;
    for (entry = pTpl->pEntryRoot; entry != NULL && entry->eEntryType == CONSTANT; entry = entry->pNext) {
        memcpy(dst, entry->data.constant.pConstant, (size_t)entry->data.constant.iLenConstant);
        dst += entry->data.constant.iLenConstant;
    }
    *dst = '\0';

    /* The base is the deepest complete directory in the trusted prefix. */
    lastSlash = (uchar *)strrchr((const char *)prefix, '/');
    if (lastSlash == NULL) {
        FINALIZE;
    }

    baseLen = (size_t)(lastSlash - prefix);
    if (baseLen == 0) {
        baseLen = 1;
    }
    CHKmalloc(base = malloc(baseLen + 1));
    memcpy(base, prefix, baseLen);
    base[baseLen] = '\0';

    CHKiRet(dynafilePathNormalize(base, &normBase));
    if (dynafilePathIsMeaningfulBase(normBase)) {
        *ppBase = normBase;
        normBase = NULL;
    }

finalize_it:
    free(prefix);
    free(base);
    free(normBase);
    RETiRet;
}

int dynafilePathTplIsInspectable(const struct template *const pTpl) {
    return pTpl != NULL && pTpl->pStrgen == NULL && !pTpl->bHaveSubtree;
}


/* Return nonzero if the name ends in "/", "/." or "/..", or is "." or "..". */
static int pathNamesDirectory(const uchar *const path) {
    const uchar *const lastSlash = (const uchar *)strrchr((const char *)path, '/');
    const uchar *const last = lastSlash == NULL ? path : lastSlash + 1;
    return last[0] == '\0' || !ustrcmp(last, (uchar *)".") || !ustrcmp(last, (uchar *)"..");
}

/* This check is a safety net on the text of the path. It is not meant to catch
 * every special case (symbolic links, bind mounts, races) and is intentionally
 * not extended further. The protection for untrusted fields is secpath-replace
 * or compatibility.defaults.secure="strict".
 * See doc/security/intended-behavior.md before you report or change this.
 */
rsRetVal dynafilePathCheck(const uchar *const fileName,
                           const uchar *const base,
                           dynafilePathVerdict_t *const pVerdict,
                           uchar **const ppChecked) {
    uchar *normPath = NULL;
    DEFiRet;

    assert(fileName != NULL);
    assert(pVerdict != NULL);
    assert(ppChecked != NULL);

    *pVerdict = DYNAFILE_PATH_OK;
    *ppChecked = NULL;
    CHKiRet(dynafilePathNormalize(fileName, &normPath));
    if (dynafilePathIsMeaningfulBase(base)) {
        if (!normalizedPathIsBelowBase(normPath, base)) {
            *pVerdict = DYNAFILE_PATH_OUTSIDE_BASE;
        }
    } else if (normPath[0] == '/' || pathStartsWithParentRef(normPath)) {
        *pVerdict = DYNAFILE_PATH_ESCAPES;
    } else if (workDirIsFilesystemRoot()) {
        *pVerdict = DYNAFILE_PATH_RELATIVE_TO_ROOT;
    }
    if (*pVerdict != DYNAFILE_PATH_OK) {
        FINALIZE;
    }

    /* Normalization drops a trailing "/", "/." or "/..". Keep a slash, so
     * that such a name still names a directory. */
    const size_t lenNorm = ustrlen(normPath);
    if (pathNamesDirectory(fileName) && normPath[lenNorm - 1] != '/') {
        uchar *const withSlash = realloc(normPath, lenNorm + 2);
        CHKmalloc(withSlash);
        normPath = withSlash;
        normPath[lenNorm] = '/';
        normPath[lenNorm + 1] = '\0';
    }
    *ppChecked = normPath;
    normPath = NULL;

finalize_it:
    free(normPath);
    RETiRet;
}
