.. SPDX-License-Identifier: Apache-2.0

.. _param-imptcp-oversizemsg-input-mode:
.. _imptcp.parameter.input.oversizemsg.input.mode:

oversizemsg.input.mode
======================

.. index::
   single: imptcp; oversizemsg.input.mode
   single: oversizemsg.input.mode

.. summary-start

Selects how oversize messages of this input are handled, overriding the global mode.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imptcp`.

:Name: oversizemsg.input.mode
:Scope: input
:Type: string
:Default: input=global setting
:Required?: no
:Introduced: 8.2612.0

Description
-----------
Overrides the global ``oversizemsg.input.mode`` for this input. The input accepts ``truncate`` (cut the message at the limit and discard the rest) and ``split`` (deliver the rest as further messages). This setting takes precedence over ``discardTruncatedMsg`` for this input; it is equivalent to ``discardTruncatedMsg="on"`` (``truncate``) or ``"off"`` (``split``).

Input usage
-----------
.. _param-imptcp-input-oversizemsg-input-mode:
.. _imptcp.parameter.input.oversizemsg.input.mode-usage:

.. code-block:: rsyslog

   input(type="imptcp" port="514" oversizemsg.input.mode="truncate")

.. code-block:: yaml

   inputs:
     - type: imptcp
       port: "514"
       oversizemsg.input.mode: "truncate"

See also
--------
See also :doc:`../../configuration/modules/imptcp` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
