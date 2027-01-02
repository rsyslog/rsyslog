#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs imtcp-tls-ossl-short-read.sh for the GnuTLS driver.
# The invariant, stimulus and oracle are described there.
export SHORT_READ_DRIVER="gtls"
. ${srcdir:-.}/imtcp-tls-ossl-short-read.sh
