.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-oversizemsg-errorfile-rotation-sizelimit:
.. _imbeats.parameter.input.oversizemsg.errorfile.rotation.sizelimit:

oversizemsg.errorFile.rotation.sizeLimit
========================================

.. index::
   single: imbeats; oversizemsg.errorFile.rotation.sizeLimit
   single: oversizemsg.errorFile.rotation.sizeLimit

.. summary-start

Discards the oversize message error file of this input and starts it anew before it would grow beyond this size.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

:Name: oversizemsg.errorFile.rotation.sizeLimit
:Scope: input
:Type: size
:Default: input=global setting
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Overrides the global ``oversizemsg.errorfile.rotation.sizelimit`` for the
oversize message error file this input writes to (its own
``oversizemsg.errorFile`` or, without one, the global file). ``0`` disables
the limit for this input. Size suffixes such as ``k``, ``m`` and ``g`` are
supported.

When appending the next oversize record would make the file grow beyond the
limit, rsyslog truncates the file to zero length and continues writing to it.
The previous content is lost; no script is run and no backup copy is kept.
This differs from omfile's ``rotation.sizeLimit``, which needs a
``rotation.sizeLimitCommand`` to resolve the situation. A single record larger
than the limit is still written to the then empty file.

The file is only discarded if the configured path names a regular file
directly. If it is a symbolic link or not a regular file, rsyslog does not
truncate it, reports this once and keeps appending without a limit.

If several inputs write to the same file with different limits, the smallest
non-zero limit is enforced for that file and rsyslog warns once.

Input usage
-----------
.. _param-imbeats-input-oversizemsg-errorfile-rotation-sizelimit:
.. _imbeats.parameter.input.oversizemsg.errorfile.rotation.sizelimit-usage:

.. code-block:: rsyslog

   input(type="imbeats" port="5044"
         oversizemsg.errorFile="/var/log/rsyslog/oversize-imbeats.json"
         oversizemsg.errorFile.rotation.sizeLimit="100m")

.. code-block:: yaml

   inputs:
     - type: imbeats
       port: "5044"
       oversizemsg.errorFile: "/var/log/rsyslog/oversize-imbeats.json"
       oversizemsg.errorFile.rotation.sizeLimit: "100m"

See also
--------
See also :ref:`param-imbeats-oversizemsg-errorfile`,
:doc:`../../configuration/modules/imbeats` and the global
:doc:`oversizemsg.* parameters <../../rainerscript/global>`.
