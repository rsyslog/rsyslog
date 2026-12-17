.. SPDX-License-Identifier: Apache-2.0

.. _param-mmlua-errorfile:
.. _mmlua.parameter.action.errorfile:

errorFile
=========

.. meta::
   :description: File that receives the Lua runtime errors and the rs.debug() lines of mmlua.
   :keywords: rsyslog, mmlua, errorFile, lua errors

.. index::
   single: mmlua; errorFile
   single: errorFile

.. summary-start

A file that receives the Lua runtime errors and the ``rs.debug()`` lines.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmlua`.

:Name: errorFile
:Scope: action
:Type: string
:Default: none
:Required?: no
:Introduced: 8.2702.0

Description
-----------
The file receives one line per Lua runtime error or ``rs.debug()`` call:

.. code-block:: none

   2026-12-16T10:12:03+0100 mmlua: error running 'request.lua': /etc/rsyslog/lua/request.lua:5: attempt to index a nil value (local 'u')

The file is opened in append mode when the configuration is loaded, and
reopened on HUP, so that a file rotated by logrotate is followed. It is
created with mode 0660, reduced by the umask of rsyslogd, as the error file of
omelasticsearch or omhttp. A line longer than about 1 KB is cut, and still
ends with a newline. An empty value or ``/dev/null`` disables it. A file that
cannot be opened is logged as an rsyslog error, and the error file stays
disabled until a HUP opens it.

Without error file
~~~~~~~~~~~~~~~~~~
It is disabled by default: a script that fails usually fails for every
message, and writes one line each. Without error file, each worker logs an
rsyslog error at the first Lua error, then at most once a minute, with the
number of errors and the latest one:

.. code-block:: none

   mmlua: 'request.lua': Lua errors since the previous report: 152, latest: /etc/rsyslog/lua/request.lua:5: attempt to index a nil value (local 'u'); set errorFile to log them all

When a worker stops, it also logs this report for the errors not reported
yet.

Action usage
------------
.. _mmlua.parameter.action.errorfile-usage:

RainerScript:

.. code-block:: rsyslog

   action(type="mmlua" luaPath="/etc/rsyslog/lua" luaFile="request.lua"
          errorFile="/var/log/rsyslog/mmlua-errors.log")

YAML:

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: mmlua
           luaPath: "/etc/rsyslog/lua"
           luaFile: "request.lua"
           errorFile: "/var/log/rsyslog/mmlua-errors.log"

See also
--------
See also :ref:`param-mmlua-luarsdebug` and
:doc:`../../configuration/modules/mmlua`.
