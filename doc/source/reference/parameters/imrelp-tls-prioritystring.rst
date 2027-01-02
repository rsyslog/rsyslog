.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-tls-prioritystring:
.. _imrelp.parameter.input.tls-prioritystring:

tls.priorityString
==================

.. index::
   single: imrelp; tls.priorityString
   single: tls.priorityString

.. meta::
   :description: Configure RELP TLS priorities or ciphers for the selected librelp TLS backend.
   :keywords: rsyslog, imrelp, RELP, librelp, TLS, GnuTLS, OpenSSL, cipher list

.. summary-start

Passes a TLS configuration string to the backend selected by librelp.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: tls.priorityString
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: Not documented

Description
-----------
The syntax and effect of this parameter depend on the TLS backend used by
librelp. The module-level :ref:`tls.tlsLib <param-imrelp-tls-tlslib>` selects
the backend when configured. Otherwise, librelp uses the default provided by
its build. Rsyslog's global ``defaultNetstreamDriver`` setting applies to
rsyslog stream drivers.

With GnuTLS, specify a `GnuTLS priority string
<https://gnutls.org/manual/html_node/Priority-Strings.html>`_. An explicit
priority string overrides the :ref:`param-imrelp-tls-compression` setting.

With OpenSSL, specify an `OpenSSL cipher list
<https://docs.openssl.org/3.0/man1/openssl-ciphers/#cipher-list-format>`_. Librelp
passes the value to ``SSL_set_cipher_list()``, which selects available cipher
suites for TLS 1.2 and earlier. TLS 1.3 cipher suite selection is outside this
parameter's scope.

Input usage
-----------
.. _param-imrelp-input-tls-prioritystring-usage:
.. _imrelp.parameter.input.tls-prioritystring-usage:

GnuTLS syntax example.

.. code-block:: rsyslog

   input(type="imrelp" port="2514" tls="on"
         tls.caCert="/etc/rsyslog/ca.pem"
         tls.myCert="/etc/rsyslog/cert.pem"
         tls.myPrivKey="/etc/rsyslog/key.pem"
         tls.authMode="name"
         tls.permittedPeer=["client1.example.com", "client2.example.com"]
         tls.priorityString="NONE:+COMP-DEFLATE")

See also
--------
See also :doc:`../../configuration/modules/imrelp`.
