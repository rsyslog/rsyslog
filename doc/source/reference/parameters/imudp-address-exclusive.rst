.. SPDX-License-Identifier: Apache-2.0

.. _param-imudp-address-exclusive:
.. _imudp.parameter.input.address-exclusive:

.. meta::
   :description: Bind an imudp listener so that no other socket can share its address and port.
   :keywords: rsyslog, imudp, address.exclusive, SO_REUSEADDR, UDP port

address.exclusive
=================

.. index::
   single: imudp; address.exclusive
   single: address.exclusive

.. summary-start

Binds the UDP listener exclusively, so no other socket can share its address and port.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imudp`.

:Name: address.exclusive
:Scope: input
:Type: binary
:Default: input=off
:Required?: no
:Introduced: 8.2702.0

Description
-----------
By default imudp sets ``SO_REUSEADDR`` on its listener sockets. This lets
overlapping listeners share a port, for example ``*`` and ``127.0.0.1``.
It also means that another local program, including one run by another
user, may bind the same address and port and receive part of the
messages meant for rsyslog. This matters most for ports above 1023,
which any local user may bind.

Set ``address.exclusive="on"`` to bind the listener without
``SO_REUSEADDR``. Then no other socket can bind the same address and port
while rsyslog holds it. Two imudp inputs that overlap on the same port
cannot both be bound in this mode; use one input or separate ports.

Input usage
-----------
.. _param-imudp-input-address-exclusive:
.. _imudp.parameter.input.address-exclusive-usage:

.. code-block:: rsyslog

   input(type="imudp" port="5514" address.exclusive="on")

YAML usage
----------
.. code-block:: yaml

   inputs:
     - type: imudp
       port: "5514"
       address.exclusive: "on"

See also
--------
See also :doc:`../../configuration/modules/imudp`.
