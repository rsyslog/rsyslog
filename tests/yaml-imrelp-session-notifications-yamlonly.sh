#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the same real-session assertions using native YAML listener parameters.
export IMRELP_SESSION_TEST_YAML=yes
. "${srcdir:=.}/imrelp-session-notifications.sh"
