#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Pass the four unsupported settings through native YAML input and action
# objects. The shared scenario checks each diagnostic and local delivery.
export MBEDTLS_OPTION_CONFIG=yaml
. "${srcdir:=.}/mbedtls-unsupported-options.sh"
