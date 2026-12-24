.. SPDX-License-Identifier: Apache-2.0

.. _ref-mmlua:

*************************************
mmlua: Lua Message Modification
*************************************

.. index:: ! mmlua

.. meta::
   :description: mmlua runs a Lua function on each message, which reads and changes the message through the rs.get, rs.set and rs.unset API.
   :keywords: rsyslog, mmlua, lua, message modification, scripting, parsing, rs.get, rs.set

.. summary-start

mmlua runs a Lua function on each message. The function reads and changes the
message through a small API: ``rs.get()``, ``rs.set()`` and ``rs.unset()``.

.. summary-end

====================  ==========================================================
**Module Name:**      **mmlua**
**Author:**           Julien Thomas @ ZENETYS
**Available since:**  8.2702.0
====================  ==========================================================

.. note::

   ``mmlua`` is a **fresh** module. Parameter names and behavior may still
   change as real-world feedback arrives.

Purpose
========

mmlua runs a Lua function on each message: the function returned by the
:ref:`luaFile <param-mmlua-luafile>` script given to the action. It reads
and changes the message through a small API, ``rs.get()``, ``rs.set()`` and
``rs.unset()``: only the values it touches are converted between rsyslog and
Lua.

Some processing is hard or impossible to express in RainerScript: loops over
keys not known in advance, decoding and rebuilding nested structures,
advanced string manipulation, functions shared by several parsers (URL or
date parsing). mmlua is meant for it. It does not replace mmnormalize:
liblognorm stays cheaper for the base split of a log line (see
:ref:`mmlua-performance`).

How to build the module
=======================

mmlua needs Lua 5.3, 5.4 or 5.5. It is not built by default. With the
development package of the distribution (``liblua5.4-dev``, ``lua-devel``),
configure finds Lua with ``pkg-config lua``:

.. code-block:: shell

   ./configure --enable-mmlua

For a Lua installed without a ``lua.pc``, for example built from source
into ``/opt/lua54``, give both ``LUA_CFLAGS`` and ``LUA_LIBS``; with only
one of them, configure still asks pkg-config. With a shared ``liblua.so``:

.. code-block:: shell

   ./configure --enable-mmlua LUA_CFLAGS="-I/opt/lua54/include" \
       LUA_LIBS="-L/opt/lua54/lib -llua -Wl,-rpath,/opt/lua54/lib"

With the static ``liblua.a``, Lua is built into ``mmlua.so``. The Lua
library must be compiled with ``-fPIC`` (``make linux MYCFLAGS=-fPIC``).
Lua C modules then use the Lua inside ``mmlua.so``; build them with the
headers of the same Lua.

.. code-block:: shell

   ./configure --enable-mmlua LUA_CFLAGS="-I/opt/lua54/include" \
       LUA_LIBS="/opt/lua54/lib/liblua.a -lm"

How it works
============

- **One Lua state per worker.** A ``lua_State`` is not thread-safe, so each
  worker thread that runs the action gets its own state, and calling the
  function takes no lock. Lua variables are therefore per worker and per
  action: a value kept from one message to the next is not shared with the
  other workers, and is lost when the worker restarts or a HUP reloads the
  scripts.
- **Checked at config load.** When the configuration is loaded, mmlua checks
  the script in a Lua state of its own, then closes it. It keeps in memory the
  source of ``luaFile`` and of the modules it requires: the workers build
  their states from this copy, not from the files.
- **Built on first use.** A worker builds its state the first time it runs
  the action: it opens the Lua libraries, installs the ``rs`` table, sets
  ``package.path`` and ``package.cpath`` from ``luaPath`` and ``luaCPath``,
  then runs ``luaFile``, which returns the function.
- **Rebuilt when a worker restarts.** A worker thread stops after
  ``queue.timeoutWorkerthreadShutdown`` of inactivity (60 seconds by
  default), which destroys its Lua states. The next worker builds new ones,
  from the same sources.
- **Reloaded on HUP.** Unless ``reloadOnHUP`` is off, a HUP reads and checks
  the scripts again; when they load, each worker rebuilds its state at its
  next message (see :ref:`mmlua-changing-scripts`).
- **Per action.** Each mmlua action has its own states: two actions using the
  same ``luaFile`` each load it in each of their workers.
- **One call per message.** The function is called without argument. When it
  returns ``false``, ``$parsesuccess`` is set to ``FAIL``, otherwise to
  ``OK`` (see :ref:`mmlua-return-value`). The message always goes on in the
  ruleset: mmlua never discards it.

Loading a file is cheap (a few tens to a few hundred µs, once per state) and
a loaded script costs nothing per message, whatever its size.

Rights of the scripts
=====================

The scripts run inside rsyslogd, with its user and its rights.
:ref:`luaSafeEnv <param-mmlua-luasafeenv>`, on by default, removes what
processing a message does not need, as its page details, but it is not a
sandbox: anyone who can write to the :ref:`luaPath <param-mmlua-luapath>` or
:ref:`luaCPath <param-mmlua-luacpath>` directories runs code in rsyslogd, and
a Lua module written in C has the full rights of rsyslogd.

Configuration Parameters
========================

.. note::

   Parameter names are case-insensitive; camelCase is recommended for
   readability.

The module has no module parameter:

.. code-block:: rsyslog

   module(load="mmlua")

.. code-block:: yaml

   modules:
     - load: mmlua

Action Parameters
-----------------

.. list-table::
   :widths: 30 70
   :header-rows: 1

   * - Parameter
     - Summary
   * - :ref:`param-mmlua-luafile`
     - .. include:: ../../reference/parameters/mmlua-luafile.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-luapath`
     - .. include:: ../../reference/parameters/mmlua-luapath.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-luacpath`
     - .. include:: ../../reference/parameters/mmlua-luacpath.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-luasafeenv`
     - .. include:: ../../reference/parameters/mmlua-luasafeenv.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-errorfile`
     - .. include:: ../../reference/parameters/mmlua-errorfile.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-luarsdebug`
     - .. include:: ../../reference/parameters/mmlua-luarsdebug.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmlua-reloadonhup`
     - .. include:: ../../reference/parameters/mmlua-reloadonhup.rst
        :start-after: .. summary-start
        :end-before: .. summary-end

.. _mmlua-rs-api:

The rs API
==========

A name is written as in a RainerScript expression, with its ``$`` sigil:
``"$msg"``, ``"$hostname"``, ``"$!url!path"``, ``"$.tmp"``, ``"$/counter"``,
and ``"$$now"`` for a system property.

rs.get(name)
------------

- **JSON variable** (``$!``, ``$.``, ``$/`` or a path below them): the value
  as a Lua value (string, integer, float, boolean or table), or ``nil`` when
  it does not exist. ``"$!"`` returns the whole tree. The value is a copy:
  changing a returned table does not change the message; write it back with
  ``rs.set()``.
- **Other property** (message property, system property): a string, as a
  template gives it (an empty ``procid`` reads ``-``).
- A JSON value nested deeper than 64 levels is returned as ``nil``.
- A name without ``$``, or an unknown property name, raises a Lua error; for
  an unknown name, rsyslog also logs ``invalid property`` at each call.

rs.set(name, value)
-------------------

- **JSON variable**: replaced by ``value``, as the RainerScript ``reset``
  statement does: an object is replaced, not merged as ``set`` would do.
  ``nil`` removes it, like ``rs.unset()``; ``rs.null`` stores a JSON null.
- **Message property**: ``msg``, ``rawmsg``, ``syslogtag``, ``hostname``,
  ``source``, ``procid``, ``msgid``, ``structured-data``, ``fromhost`` and
  ``fromhost-ip`` take a string; ``pri``, ``syslogfacility`` (0 to 24) and
  ``syslogseverity`` (0 to 7) take an integer. An unknown name, a value out of
  range or ``nil`` is ignored without error: a message property cannot be
  removed.
- **Several message properties at once**:
  ``rs.set("$", { hostname = "web1", syslogseverity = 3 })``.
- A value that cannot be converted (function, userdata, table nested deeper
  than 64 levels or cyclic, table whose keys break the
  :ref:`conversion rules <mmlua-value-conversion>`) raises a Lua error that
  gives the reason.

rs.unset(name)
--------------

Removes a JSON variable, as the RainerScript ``unset`` statement does. A
message property raises a Lua error.

rs.null
-------

A value that ``rs.set()`` stores as a JSON null, distinct from ``nil``, which
removes the variable.

rs.debug(text)
--------------

Writes ``text`` to the error file when
:ref:`luaRsDebug <param-mmlua-luarsdebug>` is on.

.. _mmlua-value-conversion:

Value conversion
================

.. list-table::
   :widths: 50 50
   :header-rows: 1

   * - rsyslog (JSON)
     - Lua
   * - string
     - string
   * - integer (64-bit)
     - integer
   * - floating point number (double)
     - float (double)
   * - boolean
     - boolean
   * - null
     - ``nil`` when read; ``rs.null`` when written
   * - object
     - table with string keys
   * - array
     - table indexed from 1

- A table whose keys are all integers from 1 is written as an array, with as
  many elements as its largest key: a missing key becomes a null. Beyond 10
  elements, at least half of them must be set: ``{[200] = 5, [404] = 1}`` is
  an error.
- Other tables are written as objects, and their keys must all be strings:
  ``{a = 1, [5] = 2}`` or ``{[0] = 1}`` is an error.
- An empty table is written as an empty object, unless its metatable has
  ``__is_array = true``: ``setmetatable({}, { __is_array = true })`` is
  written as ``[]``. ``rs.get()`` sets this metatable on the arrays it
  returns, so an empty array read and written back stays ``[]``.
- ``rs.get()`` returns ``nil`` for a JSON null: it cannot tell a null from a
  missing variable.
- String values keep their NUL bytes both ways; object keys stop at the first
  one.
- NaN and infinite floats are not checked.

.. _mmlua-return-value:

Return value and $parsesuccess
==============================

.. list-table::
   :widths: 50 50
   :header-rows: 1

   * - Outcome of the function
     - ``$parsesuccess``
   * - returns ``false``
     - ``FAIL``
   * - returns anything else, or nothing
     - ``OK``
   * - raises a Lua error
     - ``FAIL``, error written to the error file, or reported in the rsyslog
       log (see :ref:`errorFile <param-mmlua-errorfile>`)
   * - ``luaFile`` failed to load
     - ``FAIL``

When the function raises an error, the changes it made before the error stay
in the message.

.. _mmlua-changing-scripts:

Changing the scripts
====================

The scripts are read when the configuration is loaded, and their sources are
kept per action: every state of the action runs the same version, including
the states built later by new workers, even if the files change on disk.

A HUP reloads them, unless ``reloadOnHUP`` is off; logrotate usually sends one
after each rotation. mmlua checks the new version as at config load, then each
worker closes its state and builds a new one at its next message: the values
the scripts kept in their variables are lost. When the new version fails the
check (syntax error, missing module, error at load), rsyslog logs the error
and the action goes on with the previous version.

Only the modules required while ``luaFile`` loads, at its top level, are
kept. A ``require()`` called inside the function reads its file the first
time each state calls it, so different states may load different versions of
it: put the ``require()`` calls at the top of the file.

A Lua module written in C (a ``.so`` file) is loaded by the system, which
reuses the loaded copy while a Lua state holds it: a HUP usually keeps the old
version, and loads the new one only when no other state holds it. Restart
rsyslog after changing a ``.so``, and install it as a new file: overwriting it
in place can crash the process.

Examples
========

A function shared by several parsers
------------------------------------

A module returns a table of functions, without globals:

.. code-block:: lua

   -- /usr/share/rsyslog/lua/url.lua
   local M = {}

   function M.parse(s)
       -- ...
       return { scheme = scheme, domain = domain, path = path }
   end

   return M

The script of the action requires it and returns the function:

.. code-block:: lua

   -- /usr/share/rsyslog/lua/request.lua
   local url = require("url")

   return function()
       local u = url.parse(rs.get("$!http!url"))
       if not u then return false end
       rs.set("$!url", u)
   end

RainerScript:

.. code-block:: rsyslog

   module(load="mmlua")

   action(type="mmlua"
          luaPath=["/etc/rsyslog/lua", "/usr/share/rsyslog/lua"]
          luaFile="request.lua")
   if $parsesuccess == "FAIL" then {
       set $!error = "invalid URL";
   }

YAML:

.. code-block:: yaml

   modules:
     - load: mmlua

   rulesets:
     - name: main
       script: |
         action(type="mmlua"
                luaPath=["/etc/rsyslog/lua", "/usr/share/rsyslog/lua"]
                luaFile="request.lua")
         if $parsesuccess == "FAIL" then {
             set $!error = "invalid URL";
         }

Keys not known in advance
-------------------------

.. code-block:: lua

   return function()
       local kv = {}
       for k, v in rs.get("$msg"):gmatch("([%w_]+)=(%S+)") do
           kv[k] = v
       end
       rs.set("$!kv", kv)
   end

Message properties
------------------

.. code-block:: lua

   return function()
       if rs.get("$!level") == "error" then
           rs.set("$syslogseverity", 3)
       end
       rs.set("$", { hostname = rs.get("$!host"), msg = rs.get("$!text") })
   end

.. _mmlua-performance:

Performance
===========

Measured with Lua 5.4, by comparing the same work done in Lua and in
RainerScript or with mmnormalize, in CPU time per message:

- Calling a mmlua action costs almost nothing (0.1 to 0.5 µs per message).
  What costs is the work done in Lua.
- A Lua pattern is cheaper than a POSIX regex (``re_extract()``).
- Splitting a log line into fields is cheaper with mmnormalize: liblognorm
  stays the tool for the base split of a log. For a URL, both cost the same
  once the post-processing the rulebase needs is counted.
- Each ``rs.get()`` or ``rs.set()`` costs about what a RainerScript variable
  read or ``set`` costs. A post-processing made of many small field accesses
  costs the same in Lua and in RainerScript.

Writing efficient scripts
-------------------------

- Put the ``require()`` calls at the top of the file: they run once, when the
  state is built.
- Read a value once and keep it in a local: ``local msg = rs.get("$msg")``.
- Read only the fields needed: ``rs.get("$!")`` copies the whole tree, which
  costs more than reading the fields one by one when only some of them are
  used.
- Build constant tables once, outside the function.
- To split a string, anchor the patterns at a position and use position
  captures (``s:match("^...()", i)``) rather than capturing the rest of the
  string at each step: each capture is a new Lua string.

See also
========

- :doc:`mmnormalize`
- :doc:`../../rainerscript/index`

.. toctree::
   :hidden:

   ../../reference/parameters/mmlua-luafile
   ../../reference/parameters/mmlua-luapath
   ../../reference/parameters/mmlua-luacpath
   ../../reference/parameters/mmlua-luasafeenv
   ../../reference/parameters/mmlua-errorfile
   ../../reference/parameters/mmlua-luarsdebug
   ../../reference/parameters/mmlua-reloadonhup
