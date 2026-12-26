#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of ommail-smtp-timeout.sh: same oracle (the client closes the
# connection to a silent server), with smtp.timeout set through the YAML
# frontend.
export OMMAIL_SMTP_TIMEOUT_YAML=1
. ${srcdir:=.}/ommail-smtp-timeout.sh
