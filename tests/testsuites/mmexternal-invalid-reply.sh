#!/bin/sh
# Test helper for mmexternal-errorfile.sh: answer every request with a
# newline-terminated line that is not JSON, so every message hits the
# "invalid reply" skip path while the helper keeps running.
while read -r line; do
	echo "this is not json"
done
