.. SPDX-License-Identifier: Apache-2.0

.. _param-omfile-sig-provider:
.. _omfile.parameter.module.sig-provider:

sig.Provider
============

.. index::
   single: omfile; sig.Provider
   single: sig.Provider

.. summary-start

Selects a signature provider for log signing.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omfile`.

:Name: sig.Provider
:Scope: action
:Type: word
:Default: action=no signature provider
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------

Selects a signature provider for log signing. By selecting a provider,
the signature feature is turned on.

Currently there is one signature provider available: ":doc:`ksi_ls12 <../../configuration/modules/sigprov_ksi12>`".

Previous signature providers ":doc:`gt <../../configuration/modules/sigprov_gt>`" and
":doc:`ksi <../../configuration/modules/sigprov_ksi>`" are deprecated.

The provider keeps its signatures next to each log file, named like the log
file plus ``.logsig`` (and a ``.logsig.parts`` directory and a ``.ksistate``
file). With a dynafile, a rendered name that has a path component ending in
``.logsig``, ``.logsig.parts`` or ``.ksistate`` (in upper or lower case) is
therefore not written: the message is discarded and an error is logged.

Action usage
------------

.. _param-omfile-action-sig-provider:
.. _omfile.parameter.action.sig-provider:
.. code-block:: rsyslog

   action(type="omfile" sig.Provider="...")

See also
--------

See also :doc:`../../configuration/modules/omfile`.
