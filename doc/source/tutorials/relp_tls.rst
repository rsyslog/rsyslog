.. SPDX-License-Identifier: Apache-2.0

.. meta::
   :description: Set up RELP over TLS between rsyslog clients and a central server, with certificates that are checked on both sides.
   :keywords: rsyslog, relp, tls, imrelp, omrelp, certificate, authentication, permittedpeer

Forwarding Logs with RELP and TLS
=================================

.. summary-start

This tutorial shows how to send log messages from rsyslog clients to a central
server with RELP over TLS. Both sides have a certificate and check the name of
the other side.

.. summary-end

RELP confirms every message, so messages are not lost if a connection breaks.
TLS encrypts the connection. Encryption alone does not tell you who is at the
other end, so this setup also checks the certificates:

- The client sends messages only to the expected server.
- The server accepts messages only from known clients.

In this tutorial, the server is ``server.example.com``, and the clients are
``client1.example.com`` and ``client2.example.com``. Replace these names with
your own.

Requirements
------------

The modules :doc:`omrelp <../configuration/modules/omrelp>` and
:doc:`imrelp <../configuration/modules/imrelp>` must be installed. Many
distributions ship them in a separate package, for example ``rsyslog-relp``.

Step 1: Create the certificates
-------------------------------

You need one certificate authority (CA), and one certificate with its own key
for each machine, clients included:

#. Create the CA as described in :doc:`tls_cert_ca`.
#. Create a certificate for each machine as described in
   :doc:`tls_cert_machine`. Enter the name of the machine as ``dnsName``, for
   example ``client1.example.com``. The other side checks this name.

Then copy these files to each machine. The examples use the directory
``/etc/rsyslog-tls``:

- ``ca.pem``: the certificate of the CA, the same file on all machines
- ``cert.pem``: the certificate of this machine
- ``key.pem``: the private key of this machine

Only the user that rsyslog runs as may read ``key.pem``. The key of the CA,
``ca-key.pem``, stays with the CA. Never copy it to another machine.

Step 2: Configure the server
----------------------------

The server listens on port 2514 and writes the received messages to a file of
their own. ``tls.permittedPeer`` lists all clients that may send messages.

.. code-block:: rsyslog

   module(load="imrelp")

   input(type="imrelp" port="2514" ruleset="relp"
         tls="on"
         tls.caCert="/etc/rsyslog-tls/ca.pem"
         tls.myCert="/etc/rsyslog-tls/cert.pem"
         tls.myPrivKey="/etc/rsyslog-tls/key.pem"
         tls.authMode="name"
         tls.permittedPeer=["client1.example.com", "client2.example.com"])

   ruleset(name="relp") {
       action(type="omfile" file="/var/log/relp.log")
   }

The ruleset keeps the received messages apart from the local messages of the
server.

Step 3: Configure the clients
-----------------------------

The client sends all messages to the server. ``tls.permittedPeer`` is the name
in the certificate of the server. It is checked even if ``target`` is an IP
address.

.. code-block:: rsyslog

   module(load="omrelp")

   action(type="omrelp" target="server.example.com" port="2514"
          tls="on"
          tls.caCert="/etc/rsyslog-tls/ca.pem"
          tls.myCert="/etc/rsyslog-tls/cert.pem"
          tls.myPrivKey="/etc/rsyslog-tls/key.pem"
          tls.authMode="name"
          tls.permittedPeer="server.example.com"
          action.resumeRetryCount="-1"
          queue.type="linkedList"
          queue.filename="relp_fwd"
          queue.saveOnShutdown="on")

The queue keeps messages while the server cannot be reached. It needs a
``workDirectory`` in :doc:`global() <../rainerscript/global>`, which most
packages already set. For details, see :doc:`reliable_forwarding`.

Step 4: Test the connection
---------------------------

Check the configuration on each machine, then restart rsyslog:

.. code-block:: bash

   rsyslogd -N1
   systemctl restart rsyslog

Send a message on a client:

.. code-block:: bash

   logger "RELP over TLS works"

The message appears in ``/var/log/relp.log`` on the server. If it does not, look
at the messages of rsyslog on both machines. If the name in the certificate is
not listed in ``tls.permittedPeer``, rsyslog logs an ``authentication error``.
The message shows the names from the certificate.

Other ways to check the peer
----------------------------

``tls.authMode="name"`` is the recommended mode. There are two alternatives:

- ``fingerprint`` accepts only certificates whose fingerprint is listed in
  ``tls.permittedPeer``. It works without a CA.
- ``certvalid`` accepts every valid certificate of the CA. It does not check the
  name, so it is weaker than ``name``.

Always set ``tls.authMode``. With ``tls="on"`` alone, the connection is encrypted,
but you do not know who is at the other end. For details, see
:doc:`../faq/tls_anon_auth_mitm`.

See also
--------

- :ref:`param-omrelp-tls-authmode` and :ref:`param-omrelp-tls-permittedpeer`
- :ref:`param-imrelp-tls-authmode` and :ref:`param-imrelp-tls-permittedpeer`
- :doc:`tls_cert_summary`
