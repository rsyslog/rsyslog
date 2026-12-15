.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-notifyonconnectionclose:
.. _imrelp.parameter.input.notifyonconnectionclose:

notifyOnConnectionClose
=======================

.. summary-start

Log an informational message when an established RELP session closes.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: notifyOnConnectionClose
:Scope: input
:Type: boolean
:Default: input=off
:Required?: no

Description
-----------

The message gives the numeric peer address and source port, and the listener
name. An unsuccessful RELP handshake emits no close event. Sessions discarded
during listener configuration teardown do not emit this message.

Enabling this parameter requires an rsyslog build with librelp server session
peer information support. Older librelp builds can still use imrelp with the
parameter omitted or set to ``off``.

Input usage
-----------

.. code-block:: rsyslog

   input(type="imrelp" port="2514" notifyOnConnectionClose="on")

.. code-block:: yaml

   inputs:
     - type: imrelp
       port: "2514"
       notifyOnConnectionClose: "on"

See also
--------

:doc:`../../configuration/modules/imrelp`
