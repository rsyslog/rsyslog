#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The common message modification modules declare that their config can be
# loaded while another config runs (config reload,
# sFEATURERepeatableConfigLoad). A config with an action of each of them
# loads three more times, detached, with the same result, summary,
# per-action settings and messages as the first load, and each detached
# load is freed again without touching process state (see
# config-load-twice-common.sh for the oracle). Under the sanitizer lanes the
# repeated load-and-free also finds leaks and use-after-free in their
# instance code. No message is processed.
# With RSYSLOG_CONF_AS_YAML=YES (yaml-config-load-twice-mm.sh) the config is
# translated to YAML first and the YAML form is loaded.
# Each module is only used if it was built, so that the test runs with any
# configure selection; it is skipped if none of them was built.
# mmdblookup is flagged too, but needs a GeoIP database for an action and is
# covered by its own tests under RSYSLOG_TESTBENCH_LOAD_TWICE=1.
. ${srcdir:=.}/diag.sh init
. $srcdir/config-load-twice-common.sh

actions=""
nmods=0
# use_mm <module> <action parameters>
use_mm() {
	local dir
	for dir in plugins contrib; do
		if [ -f "../$dir/$1/.libs/$1.so" ]; then
			add_conf 'module(load="../'"$dir/$1/.libs/$1"'")
'
			actions="${actions}	action(type=\"$1\"$2)
"
			nmods=$((nmods + 1))
			return
		fi
	done
	echo "note: $1 not built, not part of this test"
}

generate_conf
use_mm mmjsonparse ' cookie=""'
use_mm mmnormalize ' rule=["rule=:%word:word%"]'
use_mm mmanon ' ipv4.mode="zero"'
use_mm mmutf8fix ''
use_mm mmfields ' separator=","'
use_mm mmpstrucdata ''
use_mm mmrm1stspace ''
use_mm mmtaghostname ' tag="front"'
use_mm mmjsontransform ' input="$!a" output="$!b"'
use_mm mmsequence ' mode="key" key="k" var="$!seq"'
use_mm mmcount ' appname="app"'
if [ "$nmods" -eq 0 ]; then
	echo "none of the modules was built"
	skip_test
fi
add_conf '
ruleset(name="mm") {
'"${actions}"'	action(type="omfile" file="'$(pwd)'/'${RSYSLOG_OUT_LOG}'")
}
'
CONF_FILE="${TESTCONF_NM}.conf"
if [ "$RSYSLOG_CONF_AS_YAML" == "YES" ]; then
	translate_conf_to_yaml # sets CONF_FILE to the YAML form
fi
load_twice_check "$CONF_FILE"
exit_test
