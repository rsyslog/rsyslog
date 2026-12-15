.. SPDX-License-Identifier: Apache-2.0

.. _param-imudp-oversizemsg-input-mode:
.. _imudp.parameter.input.oversizemsg.input.mode:

oversizemsg.input.mode
======================

.. index::
   single: imudp; oversizemsg.input.mode
   single: oversizemsg.input.mode

.. summary-start

Selects how oversize messages of this input are handled, overriding the global mode.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imudp`.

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
.. _param-imudp-input-oversizemsg-input-mode:
.. _imudp.parameter.input.oversizemsg.input.mode-usage:

.. code-block:: rsyslog

   input(type="imudp" port="514" oversizemsg.input.mode="truncate")

.. code-block:: yaml

   inputs:
     - type: imudp
       port: "514"
       oversizemsg.input.mode: "truncate"

See also
--------
See also :doc:`../../configuration/modules/imudp` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
