.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-luafile:
.. _mmlua.parameter.action.luafile:

luaFile
========

.. meta::
   :description: Lua script of the mmlua action, which returns the function called for each message.
   :keywords: rsyslog, mmlua, luaFile, lua script

.. index::
   single: mmlua; luaFile
   single: luaFile

.. summary-start

The Lua script of the action; it returns the function that mmlua calls for
each message.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: luaFile
:Scope: action
:Type: string
:Default: none
:Required?: yes
:Introduced: 8.2702.0

Description
-----------
The script runs when a Lua state is built, and returns the function called
for each message:

.. code-block:: lua

   local url = require("url")          -- runs once, when the state is built

   return function()                   -- runs for each message
       local u = url.parse(rs.get("$!http!url"))
       if not u then return false end
       rs.set("$!url", u)
   end

``luaFile`` is an absolute path, or a path relative to the
:ref:`luaPath <param-mmlua-luapath>` directories, where ``require()`` also
finds the modules. They are searched in order and the first file found is
used, so a script can be overridden like a module. Lua's default path is not
searched. A relative path without ``luaPath`` is a configuration error.

The file is loaded as text: a precompiled (bytecode) file is refused, and so
is a precompiled Lua module.

Top-level code
~~~~~~~~~~~~~~
The top-level code of the file runs each time a Lua state is built: once to
check the script, when the configuration is loaded and at each HUP unless
:ref:`reloadOnHUP <param-mmlua-reloadonhup>` is off, then in each worker of
the action, and again when a worker restarts. During the check there is no
message: ``rs.get()`` returns ``nil``, ``rs.set()`` and ``rs.unset()`` do
nothing. Keep the top-level code free of side effects: define functions,
build constant tables, require modules.

Check at config load
~~~~~~~~~~~~~~~~~~~~
When the configuration is loaded, mmlua builds a Lua state and runs the file,
as a worker does, then closes it. An error (file not found, syntax error,
module not found, error raised by the top-level code, a value other than a
function returned) is logged as an rsyslog error, so that:

.. list-table::
   :widths: 45 55
   :header-rows: 1

   * - Situation
     - Result
   * - ``rsyslogd -N1``
     - exits with code 1
   * - startup with ``global(abortOnUncleanConfig="on")``
     - rsyslogd does not start
   * - default startup
     - rsyslogd starts, the action exists, every message gets ``FAIL``

Fixing the file is then not enough: the workers do not reload it by
themselves. Each one logs that the scripts failed their check, and every
message goes on unchanged with ``$parsesuccess`` set to ``FAIL``, until a HUP
loads the fixed script (unless ``reloadOnHUP`` is off) or rsyslog restarts. A
worker that fails to build its state for another reason also logs the error,
with the same result for its messages.

Action usage
------------
.. _mmlua.parameter.action.luafile-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaFile="request.lua")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaFile: "request.lua"

See also
--------
See also :doc:`../../configuration/modules/mmlua`.
