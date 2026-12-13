.. SPDX-License-Identifier: Apache-2.0

.. _param-omdtls-handshaketimeout:
.. _omdtls.parameter.action.handshaketimeout:

handshakeTimeout
================

.. index::
   single: omdtls; handshakeTimeout
   single: handshakeTimeout

.. summary-start

Limits how long the DTLS client handshake may take, in milliseconds.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omdtls`.

:Name: handshakeTimeout
:Scope: action
:Type: non-negative integer (milliseconds)
:Default: action=10000
:Required?: no
:Introduced: 8.2702.0

Description
-----------
When ``omdtls`` connects to its target, it performs a DTLS handshake. If the
target does not answer, for example because nothing listens on the port or a
firewall drops the packets, the handshake used to wait without limit and the
action stalled.

With this parameter the whole handshake, including DTLS retransmissions, must
finish within the given number of milliseconds. Otherwise ``omdtls`` logs
``omdtls: handshake with <target>:<port> timed out after <n> ms`` and the
action is suspended, so the normal action retry settings
(``action.resumeInterval``, ``action.resumeRetryCount``) apply.

Set ``handshakeTimeout="0"`` to restore the previous behavior of waiting for
the handshake without a time limit.

Action usage
------------
.. _omdtls.parameter.action.handshaketimeout-usage:

.. code-block:: rsyslog

   action(type="omdtls"
          target="192.0.2.1"
          port="4433"
          handshakeTimeout="5000")

YAML usage
----------

.. code-block:: yaml

   actions:
     - type: omdtls
       target: 192.0.2.1
       port: "4433"
       handshakeTimeout: 5000

See also
--------
See also :doc:`../../configuration/modules/omdtls`.
