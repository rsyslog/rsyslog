#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imhiredis-tls-use-cert.sh with tls_verify_name="off" instead of sni: the
# input must connect although the certificate does not contain the address.
export REDIS_TLS_VERIFY_NAME=off
. "${srcdir:=.}/imhiredis-tls-use-cert.sh"
