.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-notifyonconnectionopen:
.. _imrelp.parameter.input.notifyonconnectionopen:

notifyOnConnectionOpen
======================

.. summary-start

Log an informational message when a RELP session opens.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: notifyOnConnectionOpen
:Scope: input
:Type: boolean
:Default: input=off
:Required?: no

Description
-----------

The message gives the numeric peer address and source port, and the listener
name. It is emitted only after the RELP handshake succeeds, even if the
client sends no syslog message. A bare TCP connection emits no open event.

Enabling this parameter requires an rsyslog build with librelp server session
peer information support. Older librelp builds can still use imrelp with the
parameter omitted or set to ``off``.

Input usage
-----------

.. code-block:: rsyslog

   input(type="imrelp" port="2514" notifyOnConnectionOpen="on")

.. code-block:: yaml

   inputs:
     - type: imrelp
       port: "2514"
       notifyOnConnectionOpen: "on"

See also
--------

:doc:`../../configuration/modules/imrelp`
