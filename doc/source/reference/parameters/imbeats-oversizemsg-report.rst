.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-oversizemsg-report:
.. _imbeats.parameter.input.oversizemsg.report:

oversizemsg.report
==================

.. index::
   single: imbeats; oversizemsg.report
   single: oversizemsg.report

.. summary-start

Enables or disables oversize message reports for this input, overriding the global setting.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

:Name: oversizemsg.report
:Scope: input
:Type: boolean
:Default: input=global setting
:Required?: no
:Introduced: 8.2612.0

Description
-----------
Overrides the global ``oversizemsg.report`` for this input. If ``off``, no warning is logged when a message of this input exceeds the size limit; the message is still truncated or split and still written to an error file if one is configured.

Input usage
-----------
.. _param-imbeats-input-oversizemsg-report:
.. _imbeats.parameter.input.oversizemsg.report-usage:

.. code-block:: rsyslog

   input(type="imbeats" port="5044" oversizemsg.report="off")

.. code-block:: yaml

   inputs:
     - type: imbeats
       port: "5044"
       oversizemsg.report: "off"

See also
--------
See also :doc:`../../configuration/modules/imbeats` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
