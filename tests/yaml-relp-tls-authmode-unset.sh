#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# YAML companion of relp-tls-authmode-unset.sh: the same strict / warn /
# backward-compatible checks for tls="on" without tls.authmode in omrelp and
# imrelp, written for the YAML frontend. The oracle is unchanged.
export RELP_AUTHMODE_YAML=YES
. "${srcdir:=.}/relp-tls-authmode-unset.sh"
