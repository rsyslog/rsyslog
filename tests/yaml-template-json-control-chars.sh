#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Exercise the option.json control-character oracle of
# template-json-control-chars.sh with the template defined in YAML.
export TPL_JSON_CTL_YAML=1
. ${srcdir:=.}/template-json-control-chars.sh
