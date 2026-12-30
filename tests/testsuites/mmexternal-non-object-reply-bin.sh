#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# mmexternal helper that replies with valid JSON which is not an object: an
# array or a string, selected by the message text. Any other message gets the
# regular "no change" reply. Such replies are parsed successfully and are then
# rejected by MsgSetPropsViaJSON() because of their type.
while IFS= read -r line; do
	case "$line" in
	*reply-array*) printf '[["a"],["b"]]\n' ;;
	*reply-string*) printf '"not an object"\n' ;;
	*) printf '{}\n' ;;
	esac
done
