.. SPDX-License-Identifier: Apache-2.0

.. _param-imudp-oversizemsg-errorfile:
.. _imudp.parameter.input.oversizemsg.errorfile:

oversizemsg.errorFile
=====================

.. index::
   single: imudp; oversizemsg.errorFile
   single: oversizemsg.errorFile

.. summary-start

Writes oversize messages of this input to its own error file instead of the global one.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imudp`.

:Name: oversizemsg.errorFile
:Scope: input
:Type: string
:Default: input=global setting
:Required?: no
:Introduced: 8.2612.0

Description
-----------
Overrides the global ``oversizemsg.errorfile`` for this input. Oversize messages of this input are appended as JSON lines to the given file (opened lazily, reopened on HUP). Without this parameter the global file, if any, is used.

Input usage
-----------
.. _param-imudp-input-oversizemsg-errorfile:
.. _imudp.parameter.input.oversizemsg.errorfile-usage:

.. code-block:: rsyslog

   input(type="imudp" port="514" oversizemsg.errorFile="/var/log/rsyslog/oversize-imudp.json")

.. code-block:: yaml

   inputs:
     - type: imudp
       port: "514"
       oversizemsg.errorFile: "/var/log/rsyslog/oversize-imudp.json"

See also
--------
See also :doc:`../../configuration/modules/imudp` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
