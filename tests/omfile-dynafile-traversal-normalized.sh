#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Check that omfile creates and opens the dynafile path that its containment
# check validated, not the rendered one. Both differ for names with ".." or
# with a trailing "/" or "/.". The names h1 and h2 normalize to a location
# below the template base, h3 and h4 name a directory and must keep doing so.
# Pass: the h1 and h2 records are in base/h1 and base/h2, nothing was created
# outside the base, and no regular file was created for h3 or h4. Any other result
# fails. All checks run after shutdown, so no timing is involved.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp

export TRAVERSAL_ROOT="${RSYSLOG_DYNNAME}.jail"
export DETOUR_DIR="${TRAVERSAL_ROOT}/detour"
export DETOUR_OUT="${TRAVERSAL_ROOT}/base/h1/app.log"
export SYMLINK_ESCAPE_DIR="${TRAVERSAL_ROOT}/h2"
export SYMLINK_OUT="${TRAVERSAL_ROOT}/base/h2/app.log"
export DIRNAME_OUT="${TRAVERSAL_ROOT}/base/h3"
export DOTNAME_OUT="${TRAVERSAL_ROOT}/base/h4"
rm -rf "$TRAVERSAL_ROOT"
mkdir -p "${TRAVERSAL_ROOT}/base" "${TRAVERSAL_ROOT}/linktarget"
ln -s ../linktarget "${TRAVERSAL_ROOT}/base/link"

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="dynfile" type="string" string="'$TRAVERSAL_ROOT'/base/%HOSTNAME%/%$!suffix%")
template(name="outfmt" type="string" string="%msg%\n")

$rulesetparser rsyslog.rfc5424
if $app-name == "app" then {
	set $!suffix = "app.log";
}
if $app-name == "dot" then {
	set $!suffix = ".";
}
local4.debug action(type="omfile" dynafile="dynfile" template="outfmt")
'

startup
{
	printf '<167>1 2003-03-01T01:00:00.000Z ../detour/../base/h1 app - - - traversal-detour\n'
	printf '<167>1 2003-03-01T01:00:00.000Z link/../h2 app - - - traversal-symlink\n'
	printf '<167>1 2003-03-01T01:00:00.000Z h3 dir - - - traversal-dirname\n'
	printf '<167>1 2003-03-01T01:00:00.000Z h4 dot - - - traversal-dotname\n'
} > "${RSYSLOG_DYNNAME}.input"
tcpflood -B -I "${RSYSLOG_DYNNAME}.input"
shutdown_when_empty
wait_shutdown

if [ -e "$DETOUR_DIR" ]; then
	echo "FAIL: dynafile name with a '..' detour created a directory outside the base: $DETOUR_DIR"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

if [ -e "$SYMLINK_ESCAPE_DIR" ]; then
	echo "FAIL: dynafile name with symlink/.. created output outside the base: $SYMLINK_ESCAPE_DIR"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

if ! grep -Fqx 'traversal-detour' "$DETOUR_OUT"; then
	echo "FAIL: record was not written to the normalized dynafile path: $DETOUR_OUT"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

if ! grep -Fqx 'traversal-symlink' "$SYMLINK_OUT"; then
	echo "FAIL: record was not written to the normalized dynafile path: $SYMLINK_OUT"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

if [ -f "$DIRNAME_OUT" ]; then
	echo "FAIL: dynafile name that ends in a directory created a regular file: $DIRNAME_OUT"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

if [ -f "$DOTNAME_OUT" ]; then
	echo "FAIL: dynafile name that ends in '/.' created a regular file: $DOTNAME_OUT"
	rm -rf "$TRAVERSAL_ROOT"
	error_exit 1
fi

rm -rf "$TRAVERSAL_ROOT"
exit_test
