#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Regression coverage for imuxsock UsePIDFromSystem TAG rewriting. Empty TAGs
# must append the credential PID without writing before the TAG buffer; normal,
# colon-terminated, and existing-PID TAGs must retain their established shape.
# Multiple bracket groups must yield exactly one credential PID.
# Near-capacity TAGs must accept a suffix when it fits, while a 511-byte TAG
# must remain unchanged. A near-capacity TAG that carries its own "[pid]:"
# where the credential PID does not fit must lose the sender's PID part
# (ANT-2026-7LDI5KTS over-long variant): before, the sender's "[1]:" survived
# and became %procid%. Exact output after synchronized shutdown is the oracle.
# Each sender is waited for before starting the next: $! supplies its actual
# credential PID and preserves datagram order. cmp_exact rejects any wrong PID,
# TAG, missing/extra line, or reordered output.
. "${srcdir:=.}/diag.sh" init

if ! grep -q '^#define HAVE_SCM_CREDENTIALS 1' ../config.h; then
	echo "imuxsock UsePIDFromSystem requires SCM_CREDENTIALS"
	exit 77
fi

export NUMMESSAGES=8
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines

generate_conf
add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock"
      Socket="'"$RSYSLOG_DYNNAME"'-testbench_socket"
      UsePIDFromSystem="on")

template(name="outfmt" type="string" string="%syslogtag%|%procid%|%msg%\n")
if $inputname == "imuxsock" then action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
'
startup

socket="$RSYSLOG_DYNNAME-testbench_socket"
./syslog_caller -m1 -u "$socket" -R '<13> empty' &
pid_1=$!
wait "$pid_1" || error_exit 1
./syslog_caller -m1 -u "$socket" -R '<13>tag: colon' &
pid_2=$!
wait "$pid_2" || error_exit 1
./syslog_caller -m1 -u "$socket" -R '<13>tag no-colon' &
pid_3=$!
wait "$pid_3" || error_exit 1
./syslog_caller -m1 -u "$socket" -R '<13>tag[123]: existing-pid' &
pid_4=$!
wait "$pid_4" || error_exit 1
near_tag="$(printf 'A%.0s' {1..500})"
./syslog_caller -m1 -u "$socket" -R "<13>${near_tag} near-capacity" &
pid_5=$!
wait "$pid_5" || error_exit 1
full_tag="${near_tag}AAAAAAAAAAA"
./syslog_caller -m1 -u "$socket" -R "<13>${full_tag} full-capacity" &
pid_6=$!
wait "$pid_6" || error_exit 1

./syslog_caller -m1 -u "$socket" -R '<13>tag[1][2]: multiple' &
pid_7=$!
wait "$pid_7" || error_exit 1
long_tag="$(printf 'A%.0s' {1..507})"
./syslog_caller -m1 -u "$socket" -R "<13>${long_tag}[1]: forged-pid" &
pid_8=$!
wait "$pid_8" || error_exit 1
shutdown_when_empty
wait_shutdown

export EXPECTED="[${pid_1}]:|${pid_1}| empty
tag[${pid_2}]:|${pid_2}| colon
tag[${pid_3}]:|${pid_3}| no-colon
tag[${pid_4}]:|${pid_4}| existing-pid
${near_tag}[${pid_5}]:|${pid_5}| near-capacity
${full_tag}|-| full-capacity
tag[$pid_7]:|${pid_7}| multiple
${long_tag}|-| forged-pid"
cmp_exact
exit_test
