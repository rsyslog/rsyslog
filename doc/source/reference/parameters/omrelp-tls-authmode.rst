.. SPDX-License-Identifier: Apache-2.0

.. _param-omrelp-tls-authmode:
.. _omrelp.parameter.input.tls-authmode:

TLS.AuthMode
============

.. index::
   single: omrelp; TLS.AuthMode
   single: TLS.AuthMode

.. summary-start

Selects how the certificate of the server is checked with TLS.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omrelp`.

:Name: TLS.AuthMode
:Scope: input
:Type: string
:Default: input=none
:Required?: no
:Introduced: at least 7.0.0, possibly earlier

Description
-----------
Selects how the certificate of the server is checked.

.. list-table::
   :header-rows: 1
   :widths: 18 52 30

   * - Value
     - What is checked
     - Use
   * - ``name``
     - The certificate must be signed by a CA in ``tls.caCert``, and its name
       must match :ref:`param-omrelp-tls-permittedpeer`.
     - Recommended
   * - ``fingerprint``
     - The fingerprint of the certificate must be listed in
       :ref:`param-omrelp-tls-permittedpeer`. The CA is not checked, so
       self-signed certificates work.
     - Good choice without a PKI
   * - ``certvalid``
     - The certificate must be signed by a CA in ``tls.caCert``. Its name is not
       checked, so any valid certificate of this CA is accepted.
     - Simpler alternative, weaker than ``name``
   * - ``anon``
     - Nothing. The server is not authenticated.
     - Not recommended
   * - not set (``none``)
     - No reliable check. A server without a certificate can be accepted.
     - Not recommended

In ``name`` mode, the name is compared with the subjectAltName and, as a
fallback, with the common name of the certificate. One matching name is enough.

``none`` is the state without this parameter. It is not a value you can set.

.. warning::

   ``none`` means that the server is **not authenticated**. This is also true
   if ``tls.caCert`` is set: a server with a wrong certificate is refused, but a
   server that sends no certificate at all can be accepted. An attacker
   on the network path can then receive the log messages. The connection is
   encrypted, but you do not know who is at the other end. ``anon`` has the same
   risk. Set ``name`` or ``fingerprint``.

If this parameter is not set, the result depends on
``global(compatibility.defaults.secure=...)``:

- ``warn`` (default): the configuration is accepted, and a warning is logged
- ``strict``: the configuration is refused, and rsyslog does not start. This is
  also true if the ``global()`` statement comes after the action.
- ``backward-compatible``: the configuration is accepted without a warning

An explicit ``anon`` is accepted in all three settings, with a warning in
``warn``. It exists for setups where the server cannot be authenticated. See
:doc:`../../faq/tls_anon_auth_mitm`.

.. versionchanged:: 8.2702.0

   The check for a missing mode was added. The value ``anon`` was documented
   before, but refused as an invalid mode.

Input usage
-----------
.. _param-omrelp-input-tls-authmode:
.. _omrelp.parameter.input.tls-authmode-usage:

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
