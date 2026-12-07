.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-oversizemsg-errorfile:
.. _imbeats.parameter.input.oversizemsg.errorfile:

oversizemsg.errorFile
=====================

.. index::
   single: imbeats; oversizemsg.errorFile
   single: oversizemsg.errorFile

.. summary-start

Writes oversize messages of this input to its own error file instead of the global one.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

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
.. _param-imbeats-input-oversizemsg-errorfile:
.. _imbeats.parameter.input.oversizemsg.errorfile-usage:

.. code-block:: rsyslog

   input(type="imbeats" port="5044" oversizemsg.errorFile="/var/log/rsyslog/oversize-imbeats.json")

.. code-block:: yaml

   inputs:
     - type: imbeats
       port: "5044"
       oversizemsg.errorFile: "/var/log/rsyslog/oversize-imbeats.json"

See also
--------
See also :doc:`../../configuration/modules/imbeats` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
