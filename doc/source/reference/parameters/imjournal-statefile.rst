.. SPDX-License-Identifier: Apache-2.0

.. _param-imjournal-statefile:
.. _imjournal.parameter.module.statefile:

.. meta::
   :tag: module:imjournal
   :tag: parameter:StateFile

StateFile
=========

.. index::
   single: imjournal; StateFile
   single: StateFile

.. summary-start

Specifies path to the state file holding the journal cursor.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imjournal`.

:Name: StateFile
:Scope: module
:Type: word
:Default: module=none
:Required?: no
:Introduced: at least 5.x, possibly earlier

Description
-----------
Defines where the module stores its persistent position in the journal. A relative
path is created inside rsyslog's working directory; an absolute path is used as
is.

If the configuration has imjournal ``input()`` instances, the path is a
directory with one state file per input. A regular file at that path, left by an
earlier configuration without such instances, is replaced by the directory.

.. versionchanged:: 8.2702.0
   Anything else at that path, for example a FIFO or a device node, is no
   longer removed. imjournal logs an error and cannot save its position until
   the path is corrected.

Module usage
------------
.. _param-imjournal-module-statefile:
.. _imjournal.parameter.module.statefile-usage:
.. code-block:: rsyslog

   module(load="imjournal" StateFile="...")

Legacy names (for reference)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~
.. _imjournal.parameter.legacy.imjournalstatefile:

- $imjournalStateFile — maps to StateFile (status: legacy)

.. index::
   single: imjournal; $imjournalStateFile
   single: $imjournalStateFile

See also
--------
See also :doc:`../../configuration/modules/imjournal`.
