.. SPDX-License-Identifier: Apache-2.0

.. _param-mmjsontransform-output:
.. _mmjsontransform.parameter.input.output:

output
======

.. index::
   single: mmjsontransform; output
   single: output

.. summary-start

Sets the destination property that receives the rewritten JSON tree.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/mmjsontransform`.

:Name: output
:Scope: input
:Type: string
:Default: none
:Required?: yes
:Introduced: 8.2410.0

Description
-----------

Defines where the transformed JSON object is stored on the message. The
property must be a message variable (``$!``) or a local variable (``$.``).
When the configuration uses a leading ``$`` symbol, it is stripped
automatically before validation. The module rejects other prefixes during
configuration.

A global variable (``$/``) is accepted as output only with
:ref:`overwriteOnConflict <param-mmjsontransform-overwriteonconflict>`
enabled. Without it, the module only writes an output that does not exist
yet, and it cannot guarantee that for a variable shared by all messages: two
messages handled at the same time could both find it missing. With it, each
message replaces the output, and the last one wins.

At runtime ``mmjsontransform`` verifies that the destination property does not
already exist. Attempting to overwrite an existing value leaves the message
unchanged, unless
:ref:`overwriteOnConflict <param-mmjsontransform-overwriteonconflict>` is
enabled: the transformed tree then replaces it, and the output can be the input
property itself. A property transformed in place is rewritten without a
copy.

Input usage
-----------
.. _param-mmjsontransform-output-usage:
.. _mmjsontransform.parameter.input.output-usage:

.. code-block:: rsyslog

   action(type="mmjsontransform" input="$!raw" output="$!normalized")

See also
--------
See also the :doc:`main mmjsontransform module documentation
<../../configuration/modules/mmjsontransform>`.
