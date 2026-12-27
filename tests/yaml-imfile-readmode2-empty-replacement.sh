#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imfile-readmode2-empty-replacement.sh: readMode and an
# empty escapeLF.replacement are set through the YAML frontend. The shared
# test compares the exact two output records.
export TEST_IMFILE_INDENT=1 TEST_IMFILE_YAML=1
. ${srcdir:=.}/imfile-escapelf.replacement-empty.sh
