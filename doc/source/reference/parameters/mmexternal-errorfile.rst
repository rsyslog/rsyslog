.. SPDX-License-Identifier: Apache-2.0

.. _param-mmexternal-errorfile:
.. _mmexternal.parameter.input.errorfile:

errorFile
=========

.. index::
   single: mmexternal; errorFile
   single: errorFile

.. summary-start

Writes one JSON record per message that mmexternal passes on unmodified
because the external program did not deliver a usable response.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmexternal`.

:Name: errorFile
:Scope: input
:Type: string (file path)
:Default: none
:Required?: no
:Introduced: 8.2702.0

Description
-----------
When the external program fails to return a usable response for a message,
``mmexternal`` keeps processing: the message continues through the ruleset
without the modifications the program would have applied. Without this
parameter, such a message is only reported in the rsyslog log, if at all.

If ``errorFile`` is set, ``mmexternal`` appends one line per skipped message
to this file. Each line is a JSON object with these fields:

``binary``
   The configured :ref:`param-mmexternal-binary` value.

``reason``
   Why the message was skipped. One of ``"response too long"``,
   ``"out of memory for response"``, ``"response timeout"``,
   ``"program terminated while responding"``, ``"error reading response"``,
   ``"invalid reply"`` (the reply line is not usable JSON),
   ``"request write timeout"`` or
   ``"program stopped twice during one request"``.

``rawmsg``
   The raw message as received by rsyslog.

The file is opened on first use with mode ``0660`` and is closed on HUP, so
it can be rotated like other rsyslog output files. Records are only written
when :ref:`param-mmexternal-interface-output` is ``"json"``, because no
response is expected otherwise.

The file contains message content. Place it in a directory that only the
intended readers can access.

Input usage
-----------
.. _param-mmexternal-input-errorfile:
.. _mmexternal.parameter.input.errorfile-usage:

.. code-block:: rsyslog

   module(load="mmexternal")

   action(
       type="mmexternal"
       binary="/path/to/mmexternal.py"
       responseTimeout="500"
       errorFile="/var/log/rsyslog/mmexternal-skipped.json"
   )

YAML usage
----------

.. code-block:: yaml

   modules:
     - load: mmexternal

   rulesets:
     - name: main
       script: |
         action(type="mmexternal" binary="/path/to/mmexternal.py"
                errorFile="/var/log/rsyslog/mmexternal-skipped.json")

See also
--------
See also :doc:`../../configuration/modules/mmexternal`.
