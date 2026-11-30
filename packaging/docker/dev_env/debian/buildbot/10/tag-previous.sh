#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_debian:10 rsyslog/rsyslog_dev_base_debian:10_previous
docker push rsyslog/rsyslog_dev_base_debian:10_previous
