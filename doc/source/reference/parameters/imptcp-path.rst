.. SPDX-License-Identifier: Apache-2.0

.. _param-imptcp-path:
.. _imptcp.parameter.input.path:

Path
====

.. index::
   single: imptcp; Path
   single: Path

.. summary-start

Specifies a Unix-domain socket path for the listener.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imptcp`.

:Name: Path
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: at least 5.x, possibly earlier

Description
-----------
A path on the filesystem for a unix domain socket. It is an error to specify
both ``path`` and ``port``.

.. warning::

   Place the socket only in a directory that nobody except root can change.
   This includes all parent directories. rsyslogd usually creates the socket
   as root and then sets its access rights. A user who can change the
   directory can replace the socket and interfere with this step.
   ``$PrivDropToUser`` does not prevent this, because the socket is created
   before privileges are dropped.

Input usage
-----------
.. _param-imptcp-input-path:
.. _imptcp.parameter.input.path-usage:

.. code-block:: rsyslog

   input(type="imptcp" path="...")

See also
--------
See also :doc:`../../configuration/modules/imptcp`.
