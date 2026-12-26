.. SPDX-License-Identifier: Apache-2.0

.. _param-omelasticsearch-dynerrorfile:
.. _omelasticsearch.parameter.module.dynerrorfile:

dynErrorFile
============

.. index::
   single: omelasticsearch; dynErrorFile
   single: dynErrorFile

.. summary-start

Treat `errorFile` as a template name that builds the error file name per message.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omelasticsearch`.

:Name: dynErrorFile
:Scope: action
:Type: boolean
:Default: action=off
:Required?: no
:Introduced: 8.2702.0

Description
-----------
If enabled, the value of :ref:`param-omelasticsearch-errorfile` is the name
of a template. The template is rendered for each message, and the error
record for a failed request is appended to the file with the resulting name.
This works like :ref:`param-omelasticsearch-dynsearchindex` does for the
index, and like omfile's ``dynaFile`` does for regular output files. A typical
use is one error file per index, per host or per day.

Missing parent directories are created with mode 0700.

The module keeps up to :ref:`param-omelasticsearch-dynerrorfilecachesize`
error files open. When more files are needed, the least recently used file is
closed. All error files are closed when rsyslog receives a HUP signal, so
the files can be rotated as with a static error file.

**Bulk mode:** the Elasticsearch reply to a bulk request is written as one
error record, so all messages of a request must go to the same error file.
When the rendered name changes from one message to the next, omelasticsearch
submits the current bulk request and starts a new one. Templates that change
rarely within a stream of messages (such as per index or per day) therefore
keep the bulk requests large, while a name that changes with nearly every
message results in very small requests.

Path safety
-----------
The file name is usually built from message data, which may come from
remote senders. Unlike omfile ``dynaFile``, which keeps unprotected
templates for backward compatibility, ``dynErrorFile`` only accepts the
secure form:

- The template must be a ``string`` or ``list`` template and must start with
  a fixed directory, for example ``/var/log/es-errors/``.
- Every property in the template must have secure path handling: the
  ``secpath-replace`` or ``secpath-drop`` option in string templates, or
  ``securePath="replace"`` or ``securePath="drop"`` in list templates. With
  ``global(compatibility.defaults.secure="strict")``, rsyslog applies
  ``secpath-replace`` to properties without an explicit setting, so such
  templates are accepted there as well.

Templates that do not meet these rules are rejected when the configuration
is loaded.

As a second line of defense, each rendered name must stay below the fixed
directory after ``.`` and ``..`` components are resolved, using the same
lexical check as omfile ``dynaFile``. If it does not, the error record is
discarded and an error message is logged; the message itself is not
affected. Neither check is a filesystem sandbox: they do not protect against
symlinks or other local filesystem state.

Action usage
------------
.. _param-omelasticsearch-action-dynerrorfile:
.. _omelasticsearch.parameter.action.dynerrorfile:
.. code-block:: rsyslog

   template(name="esErrFile" type="string"
            string="/var/log/es-errors/%$.index:::secpath-replace%.err")

   action(type="omelasticsearch"
          searchIndex="esIndex" dynSearchIndex="on"
          bulkmode="on"
          errorFile="esErrFile" dynErrorFile="on")

YAML usage
----------
.. code-block:: yaml

   templates:
     - name: esErrFile
       type: string
       string: "/var/log/es-errors/%$.index:::secpath-replace%.err"

   actions:
     - type: omelasticsearch
       bulkmode: "on"
       errorFile: esErrFile
       dynErrorFile: "on"

See also
--------
- :ref:`param-omelasticsearch-errorfile`
- :ref:`param-omelasticsearch-dynerrorfilecachesize`
- :doc:`../../configuration/modules/omelasticsearch`
