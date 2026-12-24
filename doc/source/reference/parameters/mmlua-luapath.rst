.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-luapath:
.. _mmlua.parameter.action.luapath:

luaPath
========

.. meta::
   :description: Directories where mmlua finds the Lua modules and a relative luaFile.
   :keywords: rsyslog, mmlua, luaPath, require, lua modules

.. index::
   single: mmlua; luaPath
   single: luaPath

.. summary-start

The directories where ``require()`` finds Lua modules, and where a relative
``luaFile`` is searched.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: luaPath
:Scope: action
:Type: array[string]
:Default: none
:Required?: no
:Introduced: 8.2702.0

Description
-----------
A directory, or an array of directories. mmlua sets ``package.path`` from
them, with ``dir/?.lua;dir/?/init.lua`` for each directory, in order. The
first file found wins, so a directory listed first overrides the same file in
the next ones:

.. code-block:: rsyslog

   luaPath=["/etc/rsyslog/lua", "/usr/share/rsyslog/lua"]

With this setting, ``require("url")`` loads ``/etc/rsyslog/lua/url.lua`` if it
exists, ``/usr/share/rsyslog/lua/url.lua`` otherwise.

``require()`` only finds the modules of these directories: without
``luaPath``, ``package.path`` is empty. The element ``;;`` stands for Lua's
default search path, the one compiled in the Lua library, so that the Lua
modules installed on the system are found too:

.. code-block:: rsyslog

   luaPath=["/etc/rsyslog/lua", ";;"]

The ``LUA_PATH`` and ``LUA_PATH_5_x`` environment variables are ignored. A
directory cannot be empty or contain ``;`` or ``?``. The standard libraries
(string, table, math...) are built in and need no path.

Anyone who can write to these directories runs code in rsyslogd: give write
access to trusted users only.

Action usage
------------
.. _mmlua.parameter.action.luapath-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua"
          luaPath=["/etc/rsyslog/lua", "/usr/share/rsyslog/lua"]
          luaFile="request.lua")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: ["/etc/rsyslog/lua", "/usr/share/rsyslog/lua"]
           luaFile: "request.lua"

See also
--------
See also :ref:`param-mmlua-luacpath` and
:doc:`../../configuration/modules/mmlua`.
