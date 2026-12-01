#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_debian:13 rsyslog/rsyslog_dev_base_debian:13_previous
docker push rsyslog/rsyslog_dev_base_debian:13_previous
