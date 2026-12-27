#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# mmexternal helper that replies, for every input message, with PROCID and
# MSGID values exactly one byte longer than the "1234" and "abcd" the test
# sends. Used by mmexternal-set-prop-longer.sh.
while IFS= read -r line; do
	printf '{"procid": "12345", "msgid": "abcde"}\n'
done
