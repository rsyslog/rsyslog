.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-tls-myprivkey:
.. _imrelp.parameter.input.tls-myprivkey:

tls.myPrivKey
=============

.. index::
   single: imrelp; tls.myPrivKey
   single: tls.myPrivKey

.. summary-start

References the private key file that matches the configured tls.myCert.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: tls.myPrivKey
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: Not documented

Description
-----------
The machine private key for the configured :ref:`param-imrelp-tls-mycert`.

Input usage
-----------
.. _param-imrelp-input-tls-myprivkey-usage:
.. _imrelp.parameter.input.tls-myprivkey-usage:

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
