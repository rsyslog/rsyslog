.. SPDX-License-Identifier: Apache-2.0

.. index:: ! omfwd; rebindOnHup

.. _param-omfwd-rebindonhup:

rebindOnHup
===========

.. summary-start

**Default:** off

**Type:** boolean

**Description:**

If set to ``on``, a HUP signal makes the action drop its current connections
(TCP) or sockets (UDP), resolve the target names again and connect anew. If
``off``, a HUP does not affect omfwd connections.

.. versionadded:: 8.2702.0

.. summary-end

This is useful after the address of a target name has changed in DNS, or to
let a load balancer assign a new backend server. It works for TCP and UDP and
for all members of a target pool.

The new connection is not made by the HUP itself. Each worker of the action
reconnects right before it sends its next messages, so messages that are being
sent when the HUP arrives are not interrupted. An action without traffic keeps
its old connection until the next message is to be sent.

If a target name cannot be resolved or the target cannot be reached after the
HUP, the target is handled like any other failed target: the action is
suspended if no target is left, and the usual retry settings apply.

HUP is also sent by typical log rotation setups. With this parameter set, each
of these signals causes a reconnect, for TLS including a new handshake.

A reconnect at fixed times can be set up by sending HUP to rsyslog
periodically, for example from a cron job or a systemd timer. Note that HUP
affects the whole rsyslog instance, for example it also makes omfile reopen its
files. To reconnect after a number of batches instead, use
``rebindInterval``. Both parameters can be used together.

With target names from ``targetSrv``, the SRV record itself is read only at
startup. After a HUP, the addresses of the host names found there are resolved
again.

Examples
--------

RainerScript:

.. code-block:: rsyslog

   action(type="omfwd"
          target="central.example.net"
          port="514"
          protocol="tcp"
          rebindOnHup="on")

YAML:

.. code-block:: yaml

   actions:
     - type: omfwd
       target: central.example.net
       port: 514
       protocol: tcp
       rebindonhup: "on"
