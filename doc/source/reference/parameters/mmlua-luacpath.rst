.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-luacpath:
.. _mmlua.parameter.action.luacpath:

luaCPath
========

.. meta::
   :description: Directories where mmlua finds the Lua modules written in C.
   :keywords: rsyslog, mmlua, luaCPath, require, C modules

.. index::
   single: mmlua; luaCPath
   single: luaCPath

.. summary-start

The directories where ``require()`` finds Lua modules written in C.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: luaCPath
:Scope: action
:Type: array[string]
:Default: none
:Required?: no
:Introduced: 8.2702.0

Description
-----------
The same as :ref:`luaPath <param-mmlua-luapath>`, for the Lua modules
written in C (such as ``cjson``): mmlua sets ``package.cpath`` from these
directories, with ``dir/?.so`` for each, and ``;;`` stands for Lua's default.
Without ``luaCPath``, ``package.cpath`` is empty and no C module can be
required. The ``LUA_CPATH`` and ``LUA_CPATH_5_x`` environment variables are
ignored.

A C module does not need to be linked against the Lua library, as is usual
for distribution packages: mmlua makes its symbols available.

A C module runs with the full rights of rsyslogd: give write access to these
directories to trusted users only.

Action usage
------------
.. _mmlua.parameter.action.luacpath-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaCPath=";;"
          luaFile="request.lua")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaCPath: ";;"
           luaFile: "request.lua"

See also
--------
See also :doc:`../../configuration/modules/mmlua`.
