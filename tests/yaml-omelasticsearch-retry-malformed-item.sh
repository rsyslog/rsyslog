#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Runs omelasticsearch-retry-malformed-item.sh with module and action from YAML:
# one invalid bulk entry must not keep the others from being retried.
# Stimulus and oracle are described there.
export USE_YAML="yes"
. ${srcdir:-.}/omelasticsearch-retry-malformed-item.sh
