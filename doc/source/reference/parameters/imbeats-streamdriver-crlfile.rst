.. SPDX-License-Identifier: Apache-2.0

.. _param-imbeats-streamdriver-crlfile:
.. _imbeats.parameter.input.streamdriver-crlfile:

StreamDriver.CRLFile
====================

.. meta::
   :description: CRL file for imbeats TLS validation.
   :keywords: rsyslog, imbeats, streamdriver crlfile

.. index::
   single: imbeats; StreamDriver.CRLFile
   single: StreamDriver.CRLFile

.. summary-start

Specify the certificate revocation list file used by TLS-enabled imbeats listeners.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imbeats`.

:Name: StreamDriver.CRLFile
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: 8.2604.0

Description
-----------
Specify the certificate revocation list file used by TLS-enabled imbeats listeners.

With the ``ossl`` driver, CRLs are checked for every certificate in the
peer's chain: a certificate issued by a revoked intermediate CA is
refused. The file must contain the CRL of the issuer of the end-entity
certificate; CRLs for higher levels are optional, but if one is present it
must be valid: an expired CRL of a root CA makes the handshake fail for every
peer whose chain ends at that CA.

.. versionchanged:: 8.2702.0

   Before, only the CRL of the CA that issued the peer certificate was used.
   See :ref:`ns_ossl_crl`.

Input usage
-----------
.. _param-imbeats-input-streamdriver-crlfile:
.. _imbeats.parameter.input.streamdriver-crlfile-usage:

.. code-block:: rsyslog

   input(type="imbeats" port="5044" streamDriver.crlFile="/etc/rsyslog/crl.pem")

See also
--------
See also :doc:`../../configuration/modules/imbeats`.
