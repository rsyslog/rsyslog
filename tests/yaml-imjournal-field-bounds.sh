#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion for imjournal-field-bounds.sh. The shared runtime scenario
# proves maxMessageSize and the accepted oversized-message policy reach the
# same bounded imjournal field backend through the YAML frontend.
export IMJOURNAL_BOUNDS_YAML=1
. ${srcdir:=.}/imjournal-field-bounds.sh
