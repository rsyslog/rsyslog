#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imhiredis-tls-use-cert.sh: the imhiredis TLS parameters, including
# sni, must have the same effect when they come from a YAML configuration.
# Setup and oracle are those of the base test.
export USE_YAML=yes
. "${srcdir:=.}/imhiredis-tls-use-cert.sh"
