.. SPDX-License-Identifier: Apache-2.0

.. _param-imtcp-streamdriver-crlfile:
.. _imtcp.parameter.input.streamdriver-crlfile:

streamDriver.CRLFile
====================

.. index::
   single: imtcp; streamDriver.CRLFile
   single: streamDriver.CRLFile

.. summary-start

Overrides the CRL file set via the global configuration.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imtcp`.

:Name: streamDriver.CRLFile
:Scope: input
:Type: string (see :doc:`../../rainerscript/constant_strings`)
:Default: input=global parameter
:Required?: no
:Introduced: 8.2308.0

Description
-----------
.. versionadded:: 8.2308.0

This permits to override the CRL (Certificate revocation list) file set via ``global()``
config object at the per-action basis. This parameter is ignored if the netstream driver
and/or its mode does not need or support certificates.

CRL checking is available with the ``ossl`` network stream driver when rsyslog
is compiled against either OpenSSL or wolfSSL. On wolfSSL builds, wolfSSL must
be compiled with ``--enable-crl``; both PEM and DER CRL files are accepted. The
GnuTLS driver also supports CRL files (see its own documentation).

With the ``ossl`` driver, CRLs are checked for every certificate in the
peer's chain, not only for the end-entity certificate: a certificate
issued by a revoked intermediate CA is refused. The file must contain
the CRL of the issuer of the end-entity certificate; CRLs for higher
levels are optional, but if one is present it must be valid: an expired
CRL of a root CA makes the handshake fail for every peer whose chain
ends at that CA.

.. versionchanged:: 8.2702.0

   Before, only the CRL of the CA that issued the peer certificate was used.
   See :ref:`ns_ossl_crl`.

Input usage
-----------
.. _param-imtcp-input-streamdriver-crlfile:
.. _imtcp.parameter.input.streamdriver-crlfile-usage:

.. code-block:: rsyslog

   input(type="imtcp" streamDriver.crlFile="/etc/ssl/crl.pem")

See also
--------
See also :doc:`../../configuration/modules/imtcp`.
