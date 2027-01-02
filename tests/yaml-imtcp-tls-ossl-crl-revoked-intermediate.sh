#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: YAML companion of imtcp-tls-ossl-crl-revoked-intermediate.sh. A
# listener that gets streamDriver.CRLFile from a YAML configuration must also
# refuse a client certificate issued by a revoked intermediate CA. Setup and
# oracle are those of the base test.
export USE_YAML=yes
. ${srcdir:=.}/imtcp-tls-ossl-crl-revoked-intermediate.sh
