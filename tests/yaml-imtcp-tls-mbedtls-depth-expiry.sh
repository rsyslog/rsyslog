#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Exercise per-listener TLS depth and expiry settings through the YAML loader.
# The shared scenario checks refusal at depth two, delivery at three, and a
# warning plus delivery when the next certificate has expired.
export MBEDTLS_DEPTH_CONFIG=yaml
. "${srcdir:=.}/imtcp-tls-mbedtls-depth-expiry.sh"
