.. SPDX-License-Identifier: Apache-2.0

.. _param-omclickhouse-timeout:
.. _omclickhouse.parameter.input.timeout:

timeout
=======

.. meta::
   :description: Set the HTTP insert timeout for omclickhouse.
   :keywords: rsyslog, omclickhouse, insert, timeout

.. index::
   single: omclickhouse; timeout
   single: timeout

.. summary-start

Limits the duration of a ClickHouse HTTP insert request in milliseconds.

.. summary-end

This parameter applies to :doc:`/configuration/modules/omclickhouse`.

:Name: timeout
:Scope: input
:Type: int (milliseconds)
:Default: 30000
:Required?: no
:Introduced: not specified

Description
-----------
By default, an insert request times out after 30 seconds. Set ``timeout="0"``
to disable this time limit. Health checks use
:ref:`param-omclickhouse-healthchecktimeout` separately.

.. versionchanged:: 8.2702.0
   The default changed from ``0`` (no time limit) to ``30000``. To keep the
   previous behavior, set ``timeout="0"`` explicitly.

Input usage
-----------
.. _omclickhouse.parameter.input.timeout-usage:

.. code-block:: rsyslog

   module(load="omclickhouse")
   action(type="omclickhouse" timeout="4500")

See also
--------
See also :doc:`/configuration/modules/omclickhouse`.
