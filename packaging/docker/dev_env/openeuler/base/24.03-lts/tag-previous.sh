#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
docker tag rsyslog/rsyslog_dev_base_openeuler:24.03-lts rsyslog/rsyslog_dev_base_openeuler:24.03-lts_previous
docker push rsyslog/rsyslog_dev_base_openeuler:24.03-lts_previous
