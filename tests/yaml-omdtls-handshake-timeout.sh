#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omdtls-handshake-timeout.sh: sets handshakeTimeout="2000"
# as a native YAML action parameter and expects the timeout error to name 2000 ms.
export OMDTLS_HS_TIMEOUT_YAML=1
. ${srcdir:=.}/omdtls-handshake-timeout.sh
