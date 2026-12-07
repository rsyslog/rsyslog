.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-oversizemsg-input-mode:
.. _imbeats.parameter.input.oversizemsg.input.mode:

oversizemsg.input.mode
======================

.. index::
   single: imbeats; oversizemsg.input.mode
   single: oversizemsg.input.mode

.. summary-start

Selects how oversize messages of this input are handled, overriding the global mode.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

:Name: oversizemsg.input.mode
:Scope: input
:Type: string
:Default: input=global setting
:Required?: no
:Introduced: 8.2612.0

Description
-----------
Overrides the global ``oversizemsg.input.mode`` for this input. This input can only ``truncate`` an oversize message (the default); ``split`` and ``accept`` are rejected for this input.

Input usage
-----------
.. _param-imbeats-input-oversizemsg-input-mode:
.. _imbeats.parameter.input.oversizemsg.input.mode-usage:

.. code-block:: rsyslog

   input(type="imbeats" port="5044" oversizemsg.input.mode="truncate")

.. code-block:: yaml

   inputs:
     - type: imbeats
       port: "5044"
       oversizemsg.input.mode: "truncate"

See also
--------
See also :doc:`../../configuration/modules/imbeats` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
