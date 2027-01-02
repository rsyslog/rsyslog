.. SPDX-License-Identifier: Apache-2.0

.. _param-imrelp-tls-authmode:
.. _imrelp.parameter.input.tls-authmode:

tls.authMode
============

.. index::
   single: imrelp; tls.authMode
   single: tls.authMode

.. summary-start

Selects how the certificates of clients are checked with TLS.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imrelp`.

:Name: tls.authMode
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: Not documented

Description
-----------
Selects how the certificate of the client is checked.

.. list-table::
   :header-rows: 1
   :widths: 18 52 30

   * - Value
     - What is checked
     - Use
   * - ``name``
     - The certificate must be signed by a CA in ``tls.caCert``, and its name
       must match :ref:`param-imrelp-tls-permittedpeer`.
     - Recommended
   * - ``fingerprint``
     - The fingerprint of the certificate must be listed in
       :ref:`param-imrelp-tls-permittedpeer`. The CA is not checked, so
       self-signed certificates work.
     - Good choice without a PKI
   * - ``certvalid``
     - The certificate must be signed by a CA in ``tls.caCert``. Its name is not
       checked, so any valid certificate of this CA is accepted.
     - Simpler alternative, weaker than ``name``
   * - ``anon``
     - Nothing. The client is not authenticated.
     - Not recommended
   * - not set (``none``)
     - No reliable check. A client without a certificate can be accepted.
     - Not recommended

In ``name`` mode, the name is compared with the subjectAltName and, as a
fallback, with the common name of the certificate. One matching name is enough.

``none`` is the state without this parameter. It is not a value you can set.

.. warning::

   ``none`` means that the client is **not authenticated**. This is also true
   if ``tls.caCert`` is set: a client with a wrong certificate is refused, but a
   client that sends no certificate at all can be accepted. Any system
   that reaches the port can then send log messages. The connection is
   encrypted, but you do not know who is at the other end. ``anon`` has the same
   risk. Set ``name`` or ``fingerprint``.

If this parameter is not set, the result depends on
``global(compatibility.defaults.secure=...)``:

- ``warn`` (default): the configuration is accepted, and a warning is logged
- ``strict``: the configuration is refused, and rsyslog does not start. This is
  also true if the ``global()`` statement comes after the input.
- ``backward-compatible``: the configuration is accepted without a warning

An explicit ``anon`` is accepted in all three settings, with a warning in
``warn``. It exists for setups where the client cannot be authenticated. See
:doc:`../../faq/tls_anon_auth_mitm`.

.. versionchanged:: 8.2702.0

   The check for a missing mode was added. The value ``anon`` was documented
   before, but refused as an invalid mode.

Input usage
-----------
.. _param-imrelp-input-tls-authmode-usage:
.. _imrelp.parameter.input.tls-authmode-usage:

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
