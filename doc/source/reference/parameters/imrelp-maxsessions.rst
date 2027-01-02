.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-maxsessions:
.. _imrelp.parameter.module.maxsessions:

.. meta::
   :description: Set the maximum number of concurrent RELP sessions accepted by imrelp.
   :keywords: imrelp, maxSessions, RELP session limit, librelp

maxSessions
===========

.. index::
   single: imrelp; maxSessions
   single: maxSessions

.. summary-start

Sets the maximum number of concurrent RELP sessions over all imrelp listeners.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: maxSessions
:Scope: module
:Type: integer
:Default: module=librelp default (500 since librelp 1.15.0)
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Sets how many RELP sessions may be open at the same time. The limit is shared by
all imrelp listeners. A connection above the limit is closed right after it is
accepted. The limit keeps remote peers from using up file descriptors and memory
by opening many connections.

librelp enforces the limit. Since librelp 1.15.0 it is 500 unless this parameter
is set, so a receiver with more than 500 simultaneous RELP clients must set a
higher value. Older librelp versions have no session limit. With them, rsyslog
reports an error message and ignores the parameter.

The value must be between 1 and 2147483647. Each session needs one file
descriptor, so make sure that the open files limit of the rsyslog process is
larger than ``maxSessions`` (for example with ``LimitNOFILE=`` in the systemd
unit).

Module usage
------------
.. _param-imrelp-module-maxsessions-usage:
.. _imrelp.parameter.module.maxsessions-usage:

.. code-block:: rsyslog

   module(load="imrelp" maxSessions="2000")

.. code-block:: yaml

   modules:
     - load: imrelp
       maxSessions: 2000

See also
--------
See also :doc:`../../configuration/modules/imrelp`.
