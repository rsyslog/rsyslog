#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Valgrind variant of yaml-omfile-gcry-invalid-info.sh, with the same oracle as
# omfile-gcry-invalid-info-vg.sh.
export USE_VALGRIND="YES"
. ${srcdir:=.}/yaml-omfile-gcry-invalid-info.sh
