.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-maxmessagesize:
.. _imbeats.parameter.input.maxmessagesize:

MaxMessageSize
==============

.. index::
   single: imbeats; MaxMessageSize
   single: MaxMessageSize

.. summary-start

Lowers the maximum message size for this input below the global maxMessageSize.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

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

Only the stored raw message text is cut at the limit. The parsed event fields under ``$!`` are still taken from the complete JSON event.

This allows a large global ``maxMessageSize`` for inputs that need it (for
example, structured JSON events) while keeping other inputs, such as syslog
over UDP or TCP, on a tighter limit. The value accepts size suffixes like
``64k``.

Input usage
-----------
.. _param-imbeats-input-maxmessagesize:
.. _imbeats.parameter.input.maxmessagesize-usage:

.. code-block:: rsyslog

   global(maxMessageSize="64k")
   input(type="imbeats" port="5044" maxMessageSize="8k")

.. code-block:: yaml

   global:
     maxMessageSize: "64k"
   inputs:
     - type: imbeats
       port: "5044"
       maxMessageSize: "8k"

See also
--------
See also :doc:`../../configuration/modules/imbeats`.
