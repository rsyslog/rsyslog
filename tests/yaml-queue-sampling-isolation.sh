#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML action queues must sample independently at equal and mixed intervals.
# Share the single-worker injection and exact post-shutdown ID checks.
. "${srcdir:=.}/queue-sampling-isolation.sh" --yaml
