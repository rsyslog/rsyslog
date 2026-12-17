#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omhttp-hup-during-post.sh: the omhttp action with
# reloadonhup="on" is configured through the YAML frontend. Setup, stimulus
# and oracle are those of the RainerScript test: a HUP during a POST in
# progress must not break that request, both messages must reach the stub,
# and rsyslog must log that it reloaded the curl handles.
export OMHTTP_HUP_YAML=1
. ${srcdir:=.}/omhttp-hup-during-post.sh
