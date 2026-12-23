#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Run the mmfields numbered-field oracle with the mmfields action and its
# separator parameter configured through the YAML frontend.
export MMFIELDS_TEST_YAML=1
. "${srcdir:=.}/mmfields-numbered.sh"
