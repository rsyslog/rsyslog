.. SPDX-License-Identifier: Apache-2.0

.. _param-imdocker-pollinginterval:
.. _imdocker.parameter.module.pollinginterval:

PollingInterval
===============

.. index::
   single: imdocker; PollingInterval
   single: PollingInterval

.. summary-start

Seconds between ``List Containers`` polls for new containers; default ``60``.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imdocker`.

:Name: PollingInterval
:Scope: module
:Type: integer
:Default: module=60
:Required?: no
:Introduced: 8.41.0

Description
-----------
Specifies the polling interval in seconds. imdocker polls for new containers by
calling the ``List containers`` Docker API.

If Docker does not answer a poll within 10 seconds, imdocker logs a warning and
tries again at the next interval. The first request at startup has no time
limit.

Module usage
------------
.. _param-imdocker-module-pollinginterval:
.. _imdocker.parameter.module.pollinginterval-usage:

.. code-block:: rsyslog

   module(load="imdocker" PollingInterval="...")

See also
--------
See also :doc:`../../configuration/modules/imdocker`.

