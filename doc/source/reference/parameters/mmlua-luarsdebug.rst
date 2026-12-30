.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-luarsdebug:
.. _mmlua.parameter.action.luarsdebug:

luaRsDebug
==========

.. meta::
   :description: Enables rs.debug() in the mmlua scripts, which writes to the error file.
   :keywords: rsyslog, mmlua, luaRsDebug, rs.debug, debugging

.. index::
   single: mmlua; luaRsDebug
   single: luaRsDebug

.. summary-start

Enables ``rs.debug()``, which writes its lines to the error file.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: luaRsDebug
:Scope: action
:Type: boolean
:Default: off
:Required?: no
:Introduced: 8.2702.0

Description
-----------
When off, the default, ``rs.debug()`` does nothing. When on, it writes its
text to the :ref:`error file <param-mmlua-errorfile>`: when ``luaRsDebug``
is on without ``errorFile``, rsyslog warns at config load that
``rs.debug()`` does nothing until ``errorFile`` is set.

Action usage
------------
.. _mmlua.parameter.action.luarsdebug-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaFile="request.lua"
          errorFile="/var/log/rsyslog/mmlua-errors.log" luaRsDebug="on")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaFile: "request.lua"
           errorFile: "/var/log/rsyslog/mmlua-errors.log"
           luaRsDebug: "on"

See also
--------
See also :doc:`../../configuration/modules/mmlua`.
