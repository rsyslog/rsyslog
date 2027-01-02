.. SPDX-License-Identifier: Apache-2.0

.. meta::
   :description: Read completed batch reports with the imbatchreport input module and configure whitespace normalization.
   :keywords: rsyslog, imbatchreport, batch reports, DeduplicateSpace

.. _ref-imbatchreport:

****************************************
imbatchreport: Batch report input module
****************************************

================  ==============================================================
**Module Name:**  **imbatchreport**
**Authors:**      Jean-Philippe Hilaire <jean-philippe.hilaire@pmu.fr> & Philippe Duveau <philippe.duveau@free.fr>
================  ==============================================================


Purpose
=======

.. summary-start

This module allows rsyslog to manage batch reports.

.. summary-end

Batch are programs launched successively to process a large amount of 
information. These programs are organized in stages with passing conditions. 
The batch ends with a global execution summary. Each Batch produces a single 
result file usually named with the name of the batch and its date of execution.

Those files have sense only when they are complete in one log. When the file is
collected it becomes useless and, as a statefile, should be deleted or renamed.

This module handle those characteristics :

- reads the complete file,

- extracts the structured data from the file (see managing structured data),

- transmit the message to output module(s),

- action is applied to the file to flag it as treated. Two different actions can be applied: delete or rename the file.

If the file is too large to be handled in the message size defined by rsyslog,
the file is renamed as a "rejected file" and a notice "File too large : <path>"
is logged instead of the content. See \$maxMessageSize

Report names are chosen by the producers. Control characters in a report
name are escaped as ``#ooo`` (octal, for example ``#012`` for a line feed)
in that notice and in the ``$!metadata!filename`` property.

.. versionchanged:: 8.2702.0
   Control characters in report names are escaped. Earlier versions copied
   the name unchanged.

**Managing structured data**

As part of the batch summary, the structure data can be provided in the batch
report file as the last part of the file. 

The last non-space char has to be a closing brace ']' then all chars between
this char up to the closest opening brace '[' are computed as structured data.

All the structured data has to be contained in the last 150 chars of the file.

In general, structured data should contain the batch name (program) and the 
start timestamp. Those two values can be extract to fill rsyslog message 
attributes.

Compile
=======

To successfully compile imbatchreport module.

    ./configure --enable-imbatchreport ...

Configuration Parameters
========================

Action Parameters
-----------------

Reports
^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "yes", "glob definition",   

Glob definition used to identify reports to manage.

Only regular files in the configured directory are processed. A symbolic
link that matches the glob is ignored and left in place; the report is
opened without following a link and its identity is checked again before
it is renamed or deleted. Wildcards are allowed in the file name only; the
directory part must name an existing directory. A symbolic link in the
directory path is only followed when it is owned by root or by the user
rsyslogd runs as, and its target is checked with the same rule; otherwise
the directory is not polled and an error is logged. On systems without
``O_PATH`` (not Linux), the directory that contains the link must also belong
to root or that user, and others must not be able to replace the link there.
This keeps a producer that owns the parent of its report directory from
redirecting rsyslogd to another account's files.
rsyslogd needs read and search (execute) permission on the report
directory. For the directories above it, search permission is sufficient on
Linux; other systems also need read permission.

Hard links are not detected: on systems where unprivileged users may create
hard links to files they do not own (``fs.protected_hardlinks=0``), do not
use a report directory that untrusted accounts can write to.

.. versionchanged:: 8.2702.0
   Earlier versions followed all symbolic links, both in the directory
   path and for files that matched the glob. Configurations that reach the
   report directory through a link owned by another non-root account must
   use the real path.

Tag
^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "yes", ,"none"

The tag to be assigned to messages read from this file. If you would like to
see the colon after the tag, you need to include it when you assign a tag
value, like so: ``tag="myTagValue:"``.

Facility
^^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", "facility\|number", "local0" 

The syslog facility to be assigned to messages read from this file. Can be
specified in textual form (e.g. ``local0``, ``local1``, ...) or as numbers (e.g.
16 for ``local0``). Textual form is suggested.

Severity
^^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", "severity\|number", "notice"

The syslog severity to be assigned to lines read. Can be specified
in textual   form (e.g. ``info``, ``warning``, ...) or as numbers (e.g. 6
for ``info``). Textual form is suggested.

DeduplicateSpace
^^^^^^^^^^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "binary", "no", "", "on"

The parameter modify the way consecutive spaces like chars are managed.
When it is set to "on", consecutive spaces like chars are reduced to a single one
and trailing space like chars are suppressed.

The supported input parameter name is ``DeduplicateSpace`` (singular).
Parameter names are case-insensitive.

For example, normalize completed reports in the current directory and rename
them after processing:

.. rsyslog-doc-sample: validate-config
   :require-plugin: imbatchreport

.. code-block:: rsyslog

   module(load="imbatchreport")
   input(type="imbatchreport" reports="./*.done" tag="batch:"
         rename=".done$ .sent .rejected" DeduplicateSpace="on")
   action(type="omfile" file="./batch-report.log")

Delete
^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", "<regex> <reject>", 

This parameter informs the module to delete the report to flag it as treated. 
If the file is too large it is renamed using the
<regex> to identify part of the file name that has to be replaced it by 
<reject>. See Examples

If a report cannot be removed (or renamed to <reject>), it stays in place,
an error is logged and the operation is retried at each polling interval
without sending the report again (unless the report changes). Other reports
are still collected. If 1000 reports of an input wait in this way, no
further report is read until one of them is finished. This is logged as an
error after a minute, and then every hour.
A report whose name does not match <regex> is skipped (the error is logged
once).

.. versionchanged:: 8.2702.0
   Earlier versions stopped the input after the first report that could not
   be removed or whose name did not match <regex>.

Rename
^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", "<regex> <sent> <reject>", 

This parameter informs the module to rename the report to flag it as treated.
The file is renamed using the <regex> to identify part of the file name that 
has to be replaced it:

- by <rename> if the file was successfully treated,

- by <reject> if the file is too large to be sent.

If the new name already exists, it is replaced only when it is a regular
file owned by the same account as the report. Otherwise, or if the rename
fails for another reason, the report stays in place, an error is logged and
the rename is retried at each polling interval without sending the report
again (unless the report changes). Other reports are still collected.
If 1000 reports of an input wait in this way, no further report is read until
one of them is finished. This is logged as an error after a minute, and then
every hour.

.. versionchanged:: 8.2702.0
   Earlier versions replaced any existing file with the new name and stopped
   the input after the first failed rename.

See #Examples

Programkey
^^^^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", , 

The attribute in structured data which contains the rsyslog APPNAME.
This attribute has to be a String between double quotes ("). 
It is used only in the form ``key="value"``; a key without ``="`` is
ignored and the configured tag is kept.

.. versionchanged:: 8.2702.0
   A bare key no longer selects text behind it as APPNAME.

Timestampkey
^^^^^^^^^^^^

.. csv-table::
  :header: "type", "mandatory", "format", "default"
  :widths: auto
  :class: parameter-table

  "string", "no", , 

The attribute in structured data which contains the rsyslog TIMESTAMP.
This attribute has to be a Number (Unix TimeStamp). 
It is used only in the form ``key=number``; a key without ``=`` is ignored
and the file modification time is kept.

.. versionchanged:: 8.2702.0
   A bare key no longer sets the timestamp to 0 (1970-01-01).

Examples
========

The example show the delete action. All files corresponding to 
"/test/\*.ok" will be treated as batch reports and will be deleted
on success or renamed from <file>.ok to <file>.rejected in other
cases.

.. code-block:: none

  module(load="imbatchreport")
  input(type="imbatchreport" reports="/test/\*.ok"
        ruleset="myruleset" tag="batch"
        delete=".ok$ .rejected"
        programkey="SHELL" timestampkey="START"
     )

The example show the rename action. All files corresponding to 
"/test/\*.ok" will be treated as batch reports and will be renamed
from <file>.ok to <file>.sent on success or 
renamed from <file>.ok to <file>.rejected in other cases.

.. code-block:: none

  module(load="imbatchreport")
  input(type="imbatchreport" reports="/test/\*.ok"
        ruleset="myruleset" tag="batch"
        rename=".ok$ .sent .rejected"
        programkey="SHELL" timestampkey="START"
     )
