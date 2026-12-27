#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of pgsql-large-result.sh: the ompgsql action is configured
# through the YAML frontend. Scenario and oracle are documented there. The
# test uses the shared database and is serialized in tests/Makefile.am.
export PGSQL_LARGE_RESULT_YAML=1
. ${srcdir:=.}/pgsql-large-result.sh
