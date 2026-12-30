#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs mmexternal-non-object-reply.sh under valgrind with leak checking. Fails
# if the json value of a rejected (non-object) helper reply is not freed.
export USE_VALGRIND="YES"
. ${srcdir:-.}/mmexternal-non-object-reply.sh
