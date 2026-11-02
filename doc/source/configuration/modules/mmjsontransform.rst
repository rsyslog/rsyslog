.. SPDX-License-Identifier: Apache-2.0

.. _ref-mmjsontransform:

********************************************
mmjsontransform: JSON Dotted Key Transformer
********************************************

====================  ==========================================================================
**Module Name:**      **mmjsontransform**
**Author:**           `rsyslog project <https://github.com/rsyslog/rsyslog>`_
**Available since:**  8.2410.0
====================  ==========================================================================

.. note::

   ``mmjsontransform`` is a **fresh** module. Parameter names and behavior may
   still change as real-world feedback arrives, so expect possible breaking
   adjustments in upcoming releases.

Purpose
=======

``mmjsontransform`` restructures JSON properties whose names contain dotted
segments. The action reads a JSON object from the configured input property and
stores the transformed tree under a dedicated output property. By default, the
module expands dotted keys into nested containers (``unflatten`` mode) so
pipelines that consume ``option.jsonfTree`` data can normalize payloads inline.
When ``mode="flatten"`` is selected, the action collapses nested objects back
into dotted keys.

Failure conditions
==================

``mmjsontransform`` leaves the message unchanged, and the action still
processes the next messages, when any of the following occur:

* In ``unflatten`` mode, a dotted key has an empty segment, such as ``a..b``.
* The input property does not resolve to a JSON object.
* The output property already exists on the message.
* Rewriting a key would overwrite an existing incompatible value (for
  example, ``{"a": 1}`` combined with ``{"a.b": 2}``).
* The output cannot be stored, because one of its parents is not an object.

With :ref:`overwriteOnConflict <param-mmjsontransform-overwriteonconflict>`
enabled, the last three replace the existing value instead. A parent that is
the whole tree, after ``reset $! = 1`` for example, or an array element is not
replaced: the message is still left unchanged.

The reason is logged as an error, unless
:ref:`reportFailures <param-mmjsontransform-reportfailures>` is off. A
missing input property also leaves the message unchanged, without any error.

Any other error, such as an out of memory, also leaves the message unchanged
and is always logged.

Each action sets the ``$parsesuccess`` variable, as mmjsonparse and
mmnormalize do: ``"OK"`` when the output was written, ``"FAIL"`` otherwise,
a missing input property included.

.. code-block:: rsyslog

   action(type="mmjsontransform" input="$!raw" output="$!event")
   if $parsesuccess == "FAIL" then {
       action(type="omfile" file="/var/log/rsyslog/untransformed.log")
   }

Notable Features
================

- :ref:`mmjsontransform-modes` — bidirectional conversion between dotted keys
  and nested containers.
- :ref:`mmjsontransform-conflict-handling` — detailed conflict reporting to
  locate incompatible payloads quickly.
- :ref:`mmjsontransform-policy` — optional YAML policy-based mode selection,
  key renaming, and field dropping before processing.
- watched policy reloads — optional automatic policy refresh with debounce
  when ``policyWatch`` is enabled.

Configuration Parameters
========================

.. note::

   Parameter names are case-insensitive; camelCase is recommended for
   readability.

Action Parameters
-----------------

.. list-table::
   :widths: 30 70
   :header-rows: 1

   * - Parameter
     - Summary
   * - :ref:`param-mmjsontransform-input`
     - .. include:: ../../reference/parameters/mmjsontransform-input.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-output`
     - .. include:: ../../reference/parameters/mmjsontransform-output.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-mode`
     - .. include:: ../../reference/parameters/mmjsontransform-mode.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-overwriteonconflict`
     - .. include:: ../../reference/parameters/mmjsontransform-overwriteonconflict.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-policy`
     - .. include:: ../../reference/parameters/mmjsontransform-policy.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-policywatch`
     - .. include:: ../../reference/parameters/mmjsontransform-policywatch.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-policywatchdebounce`
     - .. include:: ../../reference/parameters/mmjsontransform-policywatchdebounce.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmjsontransform-reportfailures`
     - .. include:: ../../reference/parameters/mmjsontransform-reportfailures.rst
        :start-after: .. summary-start
        :end-before: .. summary-end

.. _mmjsontransform-modes:

Transformation modes
====================

``mmjsontransform`` supports two modes controlled by the :ref:`mode
<param-mmjsontransform-mode>` parameter or, when configured, by the reloadable
:ref:`policy <param-mmjsontransform-policy>` file. Both modes rewrite the
entire input object before assigning it to the configured output property.

.. _mmjsontransform-mode-unflatten:

Unflatten dotted keys
---------------------

``mode="unflatten"`` (the default) expands dotted keys into nested containers.
For example ``{"a.b": 1, "a.c": 2}`` becomes ``{"a": {"b": 1, "c": 2}}``.
When the module encounters a dotted path that points to an existing
non-object value, it stops processing, leaves the output unset, and reports the
conflicting path. With ``overwriteOnConflict="on"`` the later value replaces the
earlier one instead.

.. _mmjsontransform-mode-flatten:

Flatten nested containers
-------------------------

``mode="flatten"`` performs the reverse operation. Nested objects become dotted
key paths (``{"nested": {"value": 1}}`` is rewritten to
``{"nested.value": 1}``), while arrays are preserved with their elements
recursively flattened. If flattening would overwrite an existing scalar with a
different value, the message is left unchanged and the mismatch is reported,
unless ``overwriteOnConflict="on"`` lets the later value replace it.

.. _mmjsontransform-policy-reload:

Policy reloads
==============

When :ref:`policy <param-mmjsontransform-policy>` is configured,
``mmjsontransform`` loads the YAML file during startup and reloads it on
``HUP``. When :ref:`policyWatch <param-mmjsontransform-policywatch>` is enabled,
rsyslog also watches the file for changes and reloads it after the configured
:ref:`policyWatchDebounce <param-mmjsontransform-policywatchdebounce>` quiet
period when watch support is available. If watched reloads are unavailable in
the current build or runtime environment, rsyslog logs a warning and continues
with ``HUP``-only reload behavior. Invalid updates are rejected and the
previous in-memory policy remains active.

.. _mmjsontransform-conflict-handling:

Conflict handling
=================

The module tracks the full dotted path responsible for a hierarchy conflict and
logs a user-facing error when a mismatch occurs. Review the reported path to
identify which input property must be renamed or preprocessed before retrying
the transformation.

Examples
========

Normalize and persist dotted JSON
---------------------------------

The following snippet receives JSON payloads, normalizes dotted keys into
nested objects, and writes both the structured tree and a flattened
representation to ``/tmp/out.json``::

   module(load="mmjsontransform")
   module(load="imtcp")

   input(type="imtcp" port="10514" ruleset="process-json")

   ruleset(name="process-json") {
       action(type="mmjsontransform" input="$!raw" output="$!normalized")
       action(type="mmjsontransform" mode="flatten"
              input="$!normalized" output="$!normalized_flat")
       action(type="omfile" file="/tmp/out.json"
              template="json-template")
   }

   template(name="json-template" type="string"
            string="%$!normalized%\n%$!normalized_flat%\n")

Troubleshooting
===============

When a hierarchy conflict occurs (for example, ``mode="unflatten"`` sees
``"a": "value"`` and ``"a.b": 1``), ``mmjsontransform`` logs an error that
includes the conflicting path. Inspect the reported path to determine which
input property needs to be renamed or moved before retrying the transformation.

.. toctree::
   :hidden:

   ../../reference/parameters/mmjsontransform-input
   ../../reference/parameters/mmjsontransform-output
   ../../reference/parameters/mmjsontransform-mode
   ../../reference/parameters/mmjsontransform-overwriteonconflict
   ../../reference/parameters/mmjsontransform-policy
   ../../reference/parameters/mmjsontransform-policywatch
   ../../reference/parameters/mmjsontransform-policywatchdebounce
   ../../reference/parameters/mmjsontransform-reportfailures
