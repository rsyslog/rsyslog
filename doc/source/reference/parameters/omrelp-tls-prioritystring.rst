.. SPDX-License-Identifier: Apache-2.0

.. _param-omrelp-tls-prioritystring:
.. _omrelp.parameter.input.tls-prioritystring:

TLS.PriorityString
==================

.. index::
   single: omrelp; TLS.PriorityString
   single: TLS.PriorityString

.. meta::
   :description: Configure RELP TLS priorities or ciphers for the selected librelp TLS backend.
   :keywords: rsyslog, omrelp, RELP, librelp, TLS, GnuTLS, OpenSSL, cipher list

.. summary-start

Passes a TLS configuration string to the backend selected by librelp.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omrelp`.

:Name: TLS.PriorityString
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: at least 7.0.0, possibly earlier

Description
-----------
The syntax and effect of this parameter depend on the TLS backend used by
librelp. The module-level :ref:`tls.tlsLib <param-omrelp-tls-tlslib>` selects
the backend when configured. Otherwise, librelp uses the default provided by
its build. Rsyslog's global ``defaultNetstreamDriver`` setting applies to
rsyslog stream drivers.

With GnuTLS, specify a `GnuTLS priority string
<https://gnutls.org/manual/html_node/Priority-Strings.html>`_. An explicit
priority string overrides the :ref:`param-omrelp-tls-compression` setting.

With OpenSSL, specify an `OpenSSL cipher list
<https://docs.openssl.org/3.0/man1/openssl-ciphers/#cipher-list-format>`_. Librelp
passes the value to ``SSL_set_cipher_list()``, which selects available cipher
suites for TLS 1.2 and earlier. TLS 1.3 cipher suite selection is outside this
parameter's scope.

Input usage
-----------
.. _param-omrelp-input-tls-prioritystring:
.. _omrelp.parameter.input.tls-prioritystring-usage:

GnuTLS syntax example.

.. code-block:: rsyslog

   action(type="omrelp" target="centralserv" tls="on"
          tls.caCert="/etc/rsyslog/ca.pem"
          tls.myCert="/etc/rsyslog/cert.pem"
          tls.myPrivKey="/etc/rsyslog/key.pem"
          tls.authMode="name"
          tls.permittedPeer="centralserv"
          tls.priorityString="NORMAL")

See also
--------
See also :doc:`../../configuration/modules/omrelp`.
