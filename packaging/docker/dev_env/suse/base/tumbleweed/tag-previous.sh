#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_suse:tumbleweed rsyslog/rsyslog_dev_base_suse:tumbleweed_previous
docker push rsyslog/rsyslog_dev_base_suse:tumbleweed_previous
