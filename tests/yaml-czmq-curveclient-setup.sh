#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of czmq-curveclient-setup.sh: imczmq and omczmq with
# authtype="CURVECLIENT" configured through the YAML frontend. Stimulus and
# oracle are those of the RainerScript test.
export CZMQ_CURVE_YAML=1
. ${srcdir:=.}/czmq-curveclient-setup.sh
