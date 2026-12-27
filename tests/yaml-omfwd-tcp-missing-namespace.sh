#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfwd-tcp-missing-namespace.sh: networkNamespace is set
# through the YAML frontend. The oracle (error message of the failed
# namespace switch) is documented there.
export OMFWD_MISSING_NS_YAML=1
. ${srcdir:=.}/omfwd-tcp-missing-namespace.sh
