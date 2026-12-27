#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omfwd-netns-tcp-reconnect.sh: the omfwd action with
# networkNamespace is configured through the YAML frontend. Scenario and
# oracle (no data outside of the namespace, last message arrives inside) are
# documented there.
export OMFWD_NETNS_YAML=1
. ${srcdir:=.}/omfwd-netns-tcp-reconnect.sh
