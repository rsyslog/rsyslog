.. SPDX-License-Identifier: Apache-2.0

.. meta::
   :description: The mmjsontransform overwriteOnConflict parameter lets values replace existing ones instead of leaving the message unchanged.
   :keywords: rsyslog, mmjsontransform, overwriteOnConflict, conflict, in-place transformation

.. _param-mmjsontransform-overwriteonconflict:
.. _mmjsontransform.parameter.input.overwriteonconflict:

overwriteOnConflict
===================

.. index::
   single: mmjsontransform; overwriteOnConflict
   single: overwriteOnConflict

.. summary-start

Replaces existing values instead of leaving the message unchanged on a conflict.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmjsontransform`.

:Name: overwriteOnConflict
:Scope: input
:Type: boolean
:Default: off
:Required?: no
:Introduced: 8.2702.0

Description
-----------

By default the message is left unchanged, and the reason is reported, when the
output property already exists, or when a key would overwrite an incompatible
value, for example ``{"a": 1}`` combined with ``{"a.b": 2}``.

When enabled:

* The transformed tree replaces an existing output property, and the parents
  of the output that are not objects, except the whole tree and array
  elements. The output can then be the input property itself, for an in-place
  transformation, or a global variable (``$/``), which is refused without this
  option.
* The value that comes later in the input replaces the earlier one, in both
  modes. Objects are still merged. In ``unflatten`` mode,
  ``{"a": 1, "a.b": 2}`` becomes ``{"a": {"b": 2}}`` and
  ``{"a.b": 2, "a": 1}`` becomes ``{"a": 1}``, and a dotted key with an empty
  segment, such as ``a..b``, still leaves the message unchanged.

An output whose last component is an array element, such as ``$!list[0]``, is
refused at configuration when this option is enabled, and the action is not
loaded: rsyslog can read an array element, but not replace it. A property whose
name really is ``list[0]`` is refused as well. A property inside an array
element, such as ``$!list[0]!data``, is accepted.

Input usage
-----------
.. _param-mmjsontransform-overwriteonconflict-usage:
.. _mmjsontransform.parameter.input.overwriteonconflict-usage:

.. code-block:: rsyslog

   action(type="mmjsontransform" input="$!" output="$!" overwriteOnConflict="on")

.. code-block:: yaml

   modules:
     - load: mmjsontransform
   rulesets:
     - name: main
       actions:
         - type: mmjsontransform
           input: "$!"
           output: "$!"
           overwriteOnConflict: "on"

See also
--------
See also the :doc:`main mmjsontransform module documentation
<../../configuration/modules/mmjsontransform>`.
