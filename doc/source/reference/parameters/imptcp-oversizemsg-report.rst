.. SPDX-License-Identifier: Apache-2.0

.. _param-imptcp-oversizemsg-report:
.. _imptcp.parameter.input.oversizemsg.report:

oversizemsg.report
==================

.. index::
   single: imptcp; oversizemsg.report
   single: oversizemsg.report

.. summary-start

Enables or disables oversize message reports for this input, overriding the global setting.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imptcp`.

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
.. _param-imptcp-input-oversizemsg-report:
.. _imptcp.parameter.input.oversizemsg.report-usage:

.. code-block:: rsyslog

   input(type="imptcp" port="514" oversizemsg.report="off")

.. code-block:: yaml

   inputs:
     - type: imptcp
       port: "514"
       oversizemsg.report: "off"

See also
--------
See also :doc:`../../configuration/modules/imptcp` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
