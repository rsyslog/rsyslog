#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: YAML companion of imtcp-tls-gtls-permitexpired-unknown-ca.sh.
# streamDriver.permitExpiredCerts "on" in a YAML configuration must also
# tolerate only the expiry of a certificate and no other defect. Setup and
# oracle are those of the base test.
export USE_YAML=yes
. ${srcdir:=.}/imtcp-tls-gtls-permitexpired-unknown-ca.sh
