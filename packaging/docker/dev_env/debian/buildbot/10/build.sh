#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker build $1 -t rsyslog/rsyslog_dev_buildbot_debian:10 .
