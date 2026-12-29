.. SPDX-License-Identifier: Apache-2.0

.. _param-imuxsock-usepidfromsystem:
.. _imuxsock.parameter.input.usepidfromsystem:

UsePIDFromSystem
================

.. index::
   single: imuxsock; UsePIDFromSystem
   single: UsePIDFromSystem

.. summary-start

Obtains the process ID from the log socket instead of the message.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imuxsock`.

:Name: UsePIDFromSystem
:Scope: input
:Type: boolean
:Default: input=off
:Required?: no
:Introduced: at least 7.0.0, possibly earlier

Description
-----------
Specifies if the pid being logged shall be obtained from the log socket
itself. If so, the TAG part of the message is rewritten. It is
recommended to turn this option on, but the default is "off" to keep
compatible with earlier versions of rsyslog.

The PID is patched into the TAG by the special parser only. With
``useSpecialParser="off"`` the message goes through the regular parser chain
and the PID part of the TAG is the one sent by the application.

.. versionchanged:: 8.2702.0
   If the TAG is so long that the kernel PID does not fit, a PID part
   (``[...]``) sent by the application is removed from the TAG instead of
   being kept.

   The PID replaces everything from the first ``[`` of the TAG. Before, it
   replaced only the last bracket group, so a TAG such as ``foo[a]bar[12]:``
   now becomes ``foo[PID]:``.

Input usage
-----------
.. _param-imuxsock-input-usepidfromsystem:
.. _imuxsock.parameter.input.usepidfromsystem-usage:

.. code-block:: rsyslog

   input(type="imuxsock" usePidFromSystem="on")

Legacy names (for reference)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Historic names/directives for compatibility. Do not use in new configs.
.. _imuxsock.parameter.legacy.inputunixlistensocketusepidfromsystem:

- $InputUnixListenSocketUsePIDFromSystem — maps to UsePIDFromSystem (status: legacy)

.. index::
   single: imuxsock; $InputUnixListenSocketUsePIDFromSystem
   single: $InputUnixListenSocketUsePIDFromSystem

See also
--------
See also :doc:`../../configuration/modules/imuxsock`.
