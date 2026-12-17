.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-reloadonhup:
.. _mmlua.parameter.action.reloadonhup:

reloadOnHUP
===========

.. meta::
   :description: Controls whether a HUP reloads the Lua scripts of the mmlua action.
   :keywords: rsyslog, mmlua, reloadOnHUP, HUP, reload

.. index::
   single: mmlua; reloadOnHUP
   single: reloadOnHUP

.. summary-start

Controls whether a HUP reloads the Lua scripts of the action.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: reloadOnHUP
:Scope: action
:Type: boolean
:Default: on
:Required?: no
:Introduced: 8.2702.0

Description
-----------
When on, the default, a HUP reloads the scripts (see
:ref:`mmlua-changing-scripts`). When off, the scripts are only read again on
restart. The error file is reopened on HUP either way.

Action usage
------------
.. _mmlua.parameter.action.reloadonhup-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaFile="request.lua"
          reloadOnHUP="off")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaFile: "request.lua"
           reloadOnHUP: "off"

See also
--------
See also :doc:`../../configuration/modules/mmlua`.
