#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Valgrind variant of omfile-gcry-invalid-info.sh: fails if the cipher or its
# read buffer is lost when the .encinfo file cannot be opened.
export USE_VALGRIND="YES"
. ${srcdir:=.}/omfile-gcry-invalid-info.sh
