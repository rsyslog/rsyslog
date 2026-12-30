.. SPDX-License-Identifier: Apache-2.0

.. _param-omkafka-confparam:
.. _omkafka.parameter.module.confparam:

ConfParam
=========

.. index::
   single: omkafka; ConfParam
   single: ConfParam

.. summary-start

Arbitrary librdkafka producer options `name=value`.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omkafka`.

:Name: ConfParam
:Scope: action
:Type: array[string]
:Default: action=none
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------

Permits specifying Kafka options using ``name=value`` strings.
Parameters are passed directly to librdkafka and support all its producer settings.

Values can be passwords. If librdkafka rejects an entry, the error message
shows only its name.

.. warning::

   The debug log of rsyslog can contain the whole configuration, including
   these values. Remove passwords before you share a debug log, and restrict
   who can read it and the configuration files.

   Versions before 8.2702.0 also wrote the value of a rejected entry to the
   error log. If this happened with a password, change it.

Action usage
------------

.. _param-omkafka-action-confparam:
.. _omkafka.parameter.action.confparam:
.. code-block:: rsyslog

   action(type="omkafka" confParam=["compression.codec=snappy"])

Notes
-----

- Multiple values may be set using array syntax.

See also
--------

See also :doc:`../../configuration/modules/omkafka`.

