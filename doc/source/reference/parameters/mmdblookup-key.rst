.. SPDX-License-Identifier: Apache-2.0

.. _param-mmdblookup-key:
.. _mmdblookup.parameter.input.key:

key
===

.. index::
   single: mmdblookup; key
   single: key

.. summary-start

Identifies the message field that supplies the IP address to look up.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmdblookup`.

:Name: key
:Scope: input
:Type: string (word)
:Default: none
:Required?: yes
:Introduced: 8.24.0

Description
-----------
This parameter specifies the name of the field in the message that
contains the IP address to be looked up. This is typically a JSON
property obtained from a parsed message or structured log.

The value of this field must be an IPv4 address in dotted-decimal
notation or an IPv6 address. Other forms, such as ``10.1`` or an
address with a zone id (``fe80::1%eth0``), are not looked up.

Input usage
-----------
.. _mmdblookup.parameter.input.key-usage:

.. code-block:: rsyslog

   action(type="mmdblookup"
          key="!clientip"
          mmdbFile="/etc/rsyslog.d/GeoLite2-City.mmdb"
          fields=["!continent!code", "!location"])

See also
--------
See also :doc:`../../configuration/modules/mmdblookup`.
