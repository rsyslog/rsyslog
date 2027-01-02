.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-tls:
.. _imrelp.parameter.input.tls:

tls
===

.. index::
   single: imrelp; tls
   single: tls (imrelp)

.. summary-start

Enables TLS encryption for RELP connections handled by this listener.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: tls
:Scope: input
:Type: boolean
:Default: input=off
:Required?: no
:Introduced: Not documented

Description
-----------
If set to "on", the RELP connection will be encrypted by TLS, so that the data
is protected against observers. Please note that both the client and the server
must have set ``tls`` to either "on" or "off". Other combinations lead to
unpredictable results.

Encryption alone does not tell you who the peer is. Always set
:ref:`param-imrelp-tls-authmode` together with this parameter, preferably to
``name``.

*Attention when using GnuTLS 2.10.x or older*

Versions older than GnuTLS 2.10.x may cause a crash (Segfault) under certain
circumstances. Most likely when an imrelp inputs and an omrelp output is
configured. The crash may happen when you are receiving/sending messages at the
same time. Upgrade to a newer version like GnuTLS 2.12.21 to solve the problem.

Input usage
-----------
.. _param-imrelp-input-tls-usage:
.. _imrelp.parameter.input.tls-usage:

.. code-block:: rsyslog

   input(type="imrelp" port="2514" tls="on"
         tls.caCert="/etc/rsyslog/ca.pem"
         tls.myCert="/etc/rsyslog/cert.pem"
         tls.myPrivKey="/etc/rsyslog/key.pem"
         tls.authMode="name"
         tls.permittedPeer=["client1.example.com", "client2.example.com"])

See also
--------
See also :doc:`../../configuration/modules/imrelp`.
