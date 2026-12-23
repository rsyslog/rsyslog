.. SPDX-License-Identifier: Apache-2.0

.. _param-imudp-maxmessagesize:
.. _imudp.parameter.input.maxmessagesize:

MaxMessageSize
==============

.. index::
   single: imudp; MaxMessageSize
   single: MaxMessageSize

.. summary-start

Lowers the maximum message size for this input below the global maxMessageSize.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imudp`.

:Name: MaxMessageSize
:Scope: input
:Type: size
:Default: input=global maxMessageSize
:Required?: no
:Introduced: 8.2612.0

Description
-----------
Sets a size limit for messages received by this input. The global
:doc:`maxMessageSize <../../rainerscript/global>` parameter is always the upper
bound: this setting can only **lower** the limit for this input. A larger value
has no effect beyond the global limit, and a warning is logged at startup.

A datagram larger than this value is cut at the limit.

This allows a large global ``maxMessageSize`` for inputs that need it (for
example, structured JSON events) while keeping other inputs, such as syslog
over UDP or TCP, on a tighter limit. The value accepts size suffixes like
``64k``.

Input usage
-----------
.. _param-imudp-input-maxmessagesize:
.. _imudp.parameter.input.maxmessagesize-usage:

.. code-block:: rsyslog

   global(maxMessageSize="64k")
   input(type="imudp" port="514" maxMessageSize="8k")

.. code-block:: yaml

   global:
     maxMessageSize: "64k"
   inputs:
     - type: imudp
       port: "514"
       maxMessageSize: "8k"

See also
--------
See also :doc:`../../configuration/modules/imudp`.
