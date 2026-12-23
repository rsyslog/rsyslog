#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_buildbot_ubuntu-arm:20.04 rsyslog/rsyslog_dev_buildbot_ubuntu-arm:20.04_previous
docker push rsyslog/rsyslog_dev_buildbot_ubuntu-arm:20.04_previous
