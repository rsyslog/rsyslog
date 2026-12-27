#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs imtcp-tls-ossl-short-read.sh for the GnuTLS driver and with a YAML config.
# The invariant, stimulus and oracle are described there.
export SHORT_READ_DRIVER="gtls"
export SHORT_READ_YAML="YES"
. ${srcdir:-.}/imtcp-tls-ossl-short-read.sh
