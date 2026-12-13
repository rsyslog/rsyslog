.. SPDX-License-Identifier: Apache-2.0

.. _param-mmleefparse-maxfields:
.. _mmleefparse.parameter.maxfields:

maxFields
=========

.. index::
   single: mmleefparse; maxFields
   single: maxFields

.. summary-start

Maximum number of distinct extension fields accepted in one LEEF record.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmleefparse`.

:Name: maxFields
:Scope: action
:Type: non-negative integer
:Default: 256
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Limits how many distinct extension field names ``mmleefparse`` accepts in a
single record. A record with more distinct field names is not parsed:
``$parsesuccess`` is ``FAIL`` and no partial fields are added. Repeating a
field name that was already seen does not count again. The first time the
limit takes effect, the action logs a warning.

Set ``0`` to disable the limit and restore the previous unbounded behavior.

Input usage
-----------
.. _mmleefparse.parameter.maxfields-usage:

RainerScript:

.. code-block:: rsyslog

   module(load="mmleefparse")
   action(type="mmleefparse" container="!leef" maxFields="512")

YAML:

.. code-block:: yaml

   modules:
     - load: mmleefparse
   rulesets:
     - name: main
       actions:
         - type: mmleefparse
           container: "!leef"
           maxFields: 512

See also
--------
See also the :doc:`main mmleefparse module documentation
<../../configuration/modules/mmleefparse>`.
