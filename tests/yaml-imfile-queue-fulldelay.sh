#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The YAML ruleset queue must drain all 100 imfile IDs before shutdown,
# even though one batch exceeds its fullDelayMark of 97.
. "${srcdir:=.}/imfile-queue-fulldelay.sh" yaml
