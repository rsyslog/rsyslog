.. SPDX-License-Identifier: Apache-2.0

.. _param-omrelp-tls-myprivkey:
.. _omrelp.parameter.input.tls-myprivkey:

TLS.MyPrivKey
=============

.. index::
   single: omrelp; TLS.MyPrivKey
   single: TLS.MyPrivKey

.. summary-start

Specifies the path to the machine's private key for TLS.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omrelp`.

:Name: TLS.MyPrivKey
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: at least 7.0.0, possibly earlier

Description
-----------
The machine private key.

Input usage
-----------
.. _param-omrelp-input-tls-myprivkey:
.. _omrelp.parameter.input.tls-myprivkey-usage:

.. code-block:: rsyslog

   action(type="omrelp" target="centralserv" tls="on"
          tls.caCert="/etc/rsyslog/ca.pem"
          tls.myCert="/etc/rsyslog/cert.pem"
          tls.myPrivKey="/etc/rsyslog/key.pem"
          tls.authMode="name"
          tls.permittedPeer="centralserv")

See also
--------
See also :doc:`../../configuration/modules/omrelp`.
