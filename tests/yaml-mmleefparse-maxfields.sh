#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the mmleefparse maxFields scenario (limit 2 and limit disabled) with
# the actions defined through the YAML frontend.
export MMLEEF_MAXFIELDS_YAML=YES
. ${srcdir:=.}/mmleefparse-maxfields.sh
