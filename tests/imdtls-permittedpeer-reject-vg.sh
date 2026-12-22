#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run imdtls-permittedpeer-reject.sh under valgrind. Both listeners check a
# peer certificate (name and fingerprint mode) and reject it. imdtls takes a
# reference to that certificate for the check and must release it afterwards.
# Oracle: valgrind reports the certificate as definitely lost if the reference
# is kept, which fails the test.
export USE_VALGRIND="YES"
. ${srcdir:=.}/imdtls-permittedpeer-reject.sh
