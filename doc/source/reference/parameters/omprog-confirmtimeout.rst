.. SPDX-License-Identifier: Apache-2.0

.. _param-omprog-confirmtimeout:
.. _omprog.parameter.action.confirmtimeout:

confirmTimeout
==============

.. index::
   single: omprog; confirmTimeout
   single: confirmTimeout

.. summary-start

Sets the maximum time in milliseconds to wait for message confirmations.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omprog`.

:Name: confirmTimeout
:Scope: action
:Type: integer
:Default: action=10000
:Required?: no
:Introduced: 8.38.0

Description
-----------
Specifies how long rsyslog must wait for the external program to confirm
each message when :ref:`param-omprog-confirmmessages` is set to "on".
If the program does not send a response within this timeout, it will be restarted
(see :ref:`param-omprog-signalonclose`, :ref:`param-omprog-closetimeout` and
:ref:`param-omprog-killunresponsive` for details on the cleanup sequence).
The value must be expressed in milliseconds and must be greater than zero.

The same timeout also bounds writing a message to the program. If the
program does not read its input and the pipe stays full for longer than
this timeout, the program is terminated and the action is suspended, as
for a missing confirmation. With
:ref:`param-omprog-forcesingleinstance` and
:ref:`param-omprog-usetransactions`, it also bounds how long a worker
waits for another worker's transaction to finish.

.. versionchanged:: 8.2702.0
   The timeout also applies to writing to the program and, with a shared
   single instance, to waiting for another worker's transaction.

.. seealso::

   `Interface between rsyslog and external output plugins
   <https://github.com/rsyslog/rsyslog/blob/master/plugins/external/INTERFACE.md>`_

Action usage
------------
.. _param-omprog-action-confirmtimeout:
.. _omprog.parameter.action.confirmtimeout-usage:

.. code-block:: rsyslog

   action(type="omprog"
          confirmMessages="on"
          confirmTimeout="20000")

See also
--------
See also :doc:`../../configuration/modules/omprog`.
