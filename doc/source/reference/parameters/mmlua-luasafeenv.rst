.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-luasafeenv:
.. _mmlua.parameter.action.luasafeenv:

luaSafeEnv
==========

.. meta::
   :description: Restricts the Lua environment of mmlua to what processing a message needs.
   :keywords: rsyslog, mmlua, luaSafeEnv, lua environment, security

.. index::
   single: mmlua; luaSafeEnv
   single: luaSafeEnv

.. summary-start

Restricts the Lua environment to what processing a message needs; it is not
a sandbox.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: luaSafeEnv
:Scope: action
:Type: boolean
:Default: on
:Required?: no
:Introduced: 8.2702.0

Description
-----------
When on, the default, the scripts only get what processing a message needs:
what could block the worker thread, slow down rsyslogd or break it is not
available. When off, all standard libraries are available.

.. list-table::
   :widths: 20 30 50
   :header-rows: 1

   * - What
     - With ``luaSafeEnv="on"``
     - Why
   * - ``io``
     - not available
     - a file access blocks the worker thread, and any file can be read or
       written
   * - ``debug``
     - not available
     - its hooks slow down every call, and it reaches the internals of
       functions and states, which undoes the other restrictions
   * - ``os``
     - only ``time``, ``date``, ``clock``, ``difftime``
     - the rest runs commands, which blocks the worker thread, removes files,
       reads the environment or exits rsyslogd
   * - ``dofile``, ``loadfile``, ``load``
     - not available
     - they run code from outside ``luaPath``, bypassing the text-mode check
   * - ``string.dump``
     - not available
     - gives bytecode, only of use to load it back, and bytecode can crash the
       process
   * - ``print``, ``warn`` (Lua >= 5.4)
     - not available
     - write to the stdout or stderr of rsyslogd
   * - ``collectgarbage``
     - not available
     - stopping the garbage collector lets the memory grow, forcing a full
       collection at each message costs CPU
   * - ``package``
     - not available once ``package.path`` and ``package.cpath`` are set;
       ``require()`` keeps working
     - the paths could be changed, and ``package.loadlib()`` loads any
       ``.so`` file
   * - globals
     - creating one after ``luaFile`` is loaded is an error
     - it is most often a forgotten ``local``; the existing globals can still
       be changed
   * - other libraries
     - ``coroutine``, ``table``, ``string``, ``math``, ``utf8`` and the rest
       of the base library are available
     -

``luaFile`` and the modules found by ``require()`` are loaded in text mode,
whatever ``luaSafeEnv``: a precompiled chunk is refused. With
``luaSafeEnv`` off, a script can still load bytecode itself with
``load()``, ``loadfile()`` or ``dofile()``.

The lock of the globals applies once ``luaFile`` has returned the function: a
global created at its top level is allowed, a new one created by the
function, or by a module required inside it, makes the call fail with
``assignment to undeclared global``. It catches mistakes, it does not enforce
anything: ``rawset(_G, name, value)`` still creates a global. This works with
every supported Lua version: the lock is a metatable on the global table. A
module that creates globals when it loads, instead of returning a table (as
the ``module()`` function of Lua 5.1 did), must be required at the top of the
file.

A module that needs a function that is not available, such as a C module that
relies on ``package``, works with ``luaSafeEnv="off"``.

Not a sandbox
~~~~~~~~~~~~~
The real boundary is the write access to the ``luaPath`` and ``luaCPath``
directories: anyone who can write a script there runs code in rsyslogd. There
is no limit on the CPU time or the memory a script uses, and a Lua module
written in C, found in ``luaCPath``, has the full rights of rsyslogd. Treat
the scripts like the rsyslog configuration itself: only trusted users should
be able to write them.

Action usage
------------
.. _mmlua.parameter.action.luasafeenv-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaFile="legacy.lua"
          luaSafeEnv="off")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaFile: "legacy.lua"
           luaSafeEnv: "off"

See also
--------
See also :doc:`../../configuration/modules/mmlua`.
