#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
## @brief A listener input rejected for a parameter error must not listen.
##
## Intent: imtcp, imptcp, imudp (and imbeats) linked an input instance into
## the module config before its parameters were validated. A rejected input
## then still listened, without the settings that failed or came later in
## the parameter table, e.g. without its allowedSender list.
## Each module gets an input whose failing parameter is processed AFTER
## listenPortFileName, so a wrongly activated instance would publish its
## port file:
## - imtcp: allowedSender with trailing garbage (ACL entry is rejected)
## - imptcp: framing.delimiter.regex="(" (invalid regex, checked after the loop)
## - imudp: maxMessageSize="0"
## - imbeats: workerThreads above the maximum
## Oracle: startup completes with best-effort (the healthy inputs publish
## their port files), every rejected input reports its error and publishes
## NO port file. Before the fix the rejected port files existed.
## There is no YAML companion: the testbench translates only configurations
## without errors, and the invalid inputs are the point of this test.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf 'global(AbortOnUncleanConfig="off" inputStartupPolicy="best-effort")'
mods="imtcp imudp imptcp"
if [ -e ../plugins/imbeats/.libs/imbeats.so ]; then mods="$mods imbeats"; fi
for mod in $mods; do
    require_plugin "$mod"
    case $mod in
    imtcp)   bad='allowedSender=["127.0.0.1 junk"]' ;;
    imptcp)  bad='framing.delimiter.regex="("' ;;
    imudp)   bad='maxMessageSize="0"' ;;
    imbeats) bad='workerThreads="5000"' ;;
    esac
    add_conf "
module(load=\"../plugins/$mod/.libs/$mod\")
input(type=\"$mod\" address=\"127.0.0.1\" port=\"0\"
      listenPortFileName=\"$RSYSLOG_DYNNAME.$mod.rejected\" $bad)
input(type=\"$mod\" address=\"127.0.0.1\" port=\"0\"
      listenPortFileName=\"$RSYSLOG_DYNNAME.$mod.ok\")
"
done
add_conf 'action(type="omfile" file="'$RSYSLOG_OUT_LOG'")'
startup
for mod in $mods; do
    wait_file_exists "$RSYSLOG_DYNNAME.$mod.ok"
done
shutdown_when_empty
wait_shutdown
for mod in $mods; do
    case $mod in
    imtcp)   msg='Invalid extra data after allowedSender entry' ;;
    imptcp)  msg='imptcp: error in framing.delimiter.regex' ;;
    imudp)   msg="imudp: invalid value for 'maxMessageSize'" ;;
    imbeats) msg="imbeats: invalid value for 'workerThreads'" ;;
    esac
    content_check "$msg" "$RSYSLOG_OUT_LOG"
    if [ -e "$RSYSLOG_DYNNAME.$mod.rejected" ]; then
        echo "FAIL: rejected $mod input is listening (port file exists)"
        error_exit 1
    fi
done
exit_test
