.. SPDX-License-Identifier: Apache-2.0

.. _param-imtcp-maxmessagesize:
.. _imtcp.parameter.input.maxmessagesize:

MaxMessageSize
==============

.. index::
   single: imtcp; MaxMessageSize
   single: MaxMessageSize

.. summary-start

Lowers the maximum message size for this input below the global maxMessageSize.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imtcp`.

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

Longer frames are handled like exceeding the global limit: the excess is truncated or split according to the usual imtcp rules (see also ``discardTruncatedMsg``).

This allows a large global ``maxMessageSize`` for inputs that need it (for
example, structured JSON events) while keeping other inputs, such as syslog
over UDP or TCP, on a tighter limit. The value accepts size suffixes like
``64k``.

Input usage
-----------
.. _param-imtcp-input-maxmessagesize:
.. _imtcp.parameter.input.maxmessagesize-usage:

.. code-block:: rsyslog

   global(maxMessageSize="64k")
   input(type="imtcp" port="514" maxMessageSize="8k")

.. code-block:: yaml

   global:
     maxMessageSize: "64k"
   inputs:
     - type: imtcp
       port: "514"
       maxMessageSize: "8k"

See also
--------
See also :doc:`../../configuration/modules/imtcp`.
