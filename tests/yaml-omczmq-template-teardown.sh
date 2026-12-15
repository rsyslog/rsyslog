#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of omczmq-template-teardown.sh: the omczmq actions with an
# explicit template (and dynatopic topics) are configured through the YAML
# frontend. Stimulus and oracle are those of the RainerScript test: rsyslogd
# must shut down without freeing a template name twice.
export OMCZMQ_TEMPLATE_YAML=1
. ${srcdir:=.}/omczmq-template-teardown.sh
