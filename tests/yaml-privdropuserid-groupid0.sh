#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of rscript_privdropuserid-groupid0.sh: privdrop.user.id and
# privdrop.group.id="0" set in the YAML global section. Same oracle: the user
# drop takes effect and no "cannot be less than one" error is logged.
export PRIVDROP_GROUPID0_YAML=1
. "${srcdir:=.}/rscript_privdropuserid-groupid0.sh"
