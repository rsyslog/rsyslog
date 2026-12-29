/* SPDX-License-Identifier: Apache-2.0 */
/* dynafile_path.h
 * Lexical path containment checks for template-generated file names.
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
#ifndef INCLUDED_DYNAFILE_PATH_H
#define INCLUDED_DYNAFILE_PATH_H

struct template;

/** Result of checking a rendered file name against its template base. */
typedef enum {
    DYNAFILE_PATH_OK = 0, /**< path is acceptable */
    DYNAFILE_PATH_OUTSIDE_BASE, /**< path leaves the fixed base directory */
    DYNAFILE_PATH_ESCAPES, /**< no base: path is absolute or starts with ".." */
    DYNAFILE_PATH_RELATIVE_TO_ROOT /**< no base: relative path while cwd is "/" */
} dynafilePathVerdict_t;

/** Return nonzero if a normalized base is usable for containment checks. */
int dynafilePathIsMeaningfulBase(const uchar *path);

/** Normalize a path lexically; *ppNorm is newly allocated on success. */
rsRetVal dynafilePathNormalize(const uchar *path, uchar **ppNorm);

/** Derive the normalized fixed leading directory of a file name template. */
rsRetVal dynafilePathDeriveBase(const struct template *pTpl, uchar **ppBase);

/** Return nonzero if the template's constant prefix can be inspected. */
int dynafilePathTplIsInspectable(const struct template *pTpl);

/**
 * Check a rendered file name. If base is meaningful, the name must normalize
 * to a location below it. Without a base, absolute names and leading ".." are
 * rejected, and relative names are rejected while the working directory is
 * the filesystem root. This is a lexical check, not a filesystem sandbox.
 *
 * If the verdict is DYNAFILE_PATH_OK, *ppChecked receives the newly allocated
 * normalized name; otherwise it is NULL. The caller must open that name and not
 * the rendered one, because the kernel resolves ".." against the filesystem and
 * may end up elsewhere. A name that ends in a directory keeps a trailing slash,
 * so that no regular file is created for it.
 */
rsRetVal dynafilePathCheck(const uchar *fileName,
                           const uchar *base,
                           dynafilePathVerdict_t *pVerdict,
                           uchar **ppChecked);

#endif /* #ifndef INCLUDED_DYNAFILE_PATH_H */
