#!/bin/ash
# SPDX-License-Identifier: Apache-2.0
if [ "$DEBUG" = "on" ]; then
	echo "container in debug mode, environment is: "
	env
	set -x
fi
if [ -f tools/$1 ]; then
	. tools/$1
else
	echo "ERROR: command not known: $*"
	echo
	. tools/help
	exit 1
fi
