.. SPDX-License-Identifier: Apache-2.0

.. _module-pmrelayed:

****************************************
pmrelayed: Relayed sender data restorer
****************************************

.. index:: ! pmrelayed

.. meta::
   :description: pmrelayed restores the $fromhost-ip, $fromhost, $fromhost-port and $timegenerated properties of relayed messages from a JSON header, and can set $! and $. variables.
   :keywords: rsyslog, pmrelayed, parser, relay, fromhost-ip, fromhost, fromhost-port, timegenerated, omfwd

.. summary-start

pmrelayed restores the ``$fromhost-ip``, ``$fromhost``, ``$fromhost-port``
and ``$timegenerated`` properties of relayed messages from a JSON header
placed in front of the raw message, then lets the next parsers parse that
message. The header can also set variables in the ``$!`` and ``$.`` scopes.

.. summary-end

===========================  ===========================================================================
**Module Name:**             **pmrelayed**
===========================  ===========================================================================


Purpose
========

When rsyslog forwards messages to another rsyslog, the receiver sees the
relay as the sender: ``$fromhost-ip``, ``$fromhost`` and ``$fromhost-port``
are those of the relay, and ``$timegenerated`` is the time the receiver got
the message.

pmrelayed restores this data from a JSON header that the relay puts in front
of the raw message:

.. code-block:: none

   <prefix>{"fromhost-ip":"192.0.2.1","fromhost":"host1.example.net","fromhost-port":51514,"timegenerated":"2026-12-08T17:00:00.123456+01:00"}<original raw message>

Like the pmaixforwardedfrom parser, pmrelayed does not parse the
message itself. It applies the JSON header, removes it from the raw message
together with the prefix (if any), and lets the next parsers of the chain
parse the original message, which starts right after the closing brace.

Header
======

The header is a JSON object. Every key is optional, so ``{}`` is a valid
header.

``fromhost-ip``
   Takes an IPv4 or IPv6 address string and sets ``$fromhost-ip``; ``null``
   or an empty string clears it. An IPv6 address may end with a zone index,
   as in ``fe80::1%eth0``.

``fromhost``
   Takes a host name or an IP address string of at most 253 characters,
   made only of letters, digits, ``.``, ``-``, ``_``, ``:`` and ``%``, and
   sets ``$fromhost``; ``null`` or an empty string clears it.

``fromhost-port``
   Takes a port from 1 to 65535, as a JSON integer or as a decimal string
   without sign, space or leading zero, and sets ``$fromhost-port``;
   ``null``, an empty string, ``0`` or ``"0"`` clears it.

``timegenerated``
   Takes an RFC 3339 date string and sets ``$timegenerated``.

Keys starting with ``!`` or ``.``
   Set the variable of that name: ``"!site"`` sets ``$!site``, ``".hop"``
   sets ``$.hop`` and ``"!a!b"`` sets ``$!a!b``. The JSON value is stored as
   it is, whatever it holds, as a
   :doc:`reset <../../rainerscript/variable_property_types>` statement does.

Any other key, as well as any invalid value, is ignored.

A message that does not start with the prefix and a JSON object is passed on
unchanged. So is a message made only of the header, with no original message
after it.

Configuration Parameters
========================

The module provides the parser ``rsyslog.relayed``, which has an empty
prefix. A parser instance with parameters is created with the ``parser()``
statement. See below.

.. note::

   Parameter names are case-insensitive; camelCase is recommended for
   readability.

Parser Parameters
-----------------

.. list-table::
   :widths: 30 70
   :header-rows: 1

   * - Parameter
     - Summary
   * - :ref:`param-pmrelayed-prefix`
     - .. include:: ../../reference/parameters/pmrelayed-prefix.rst
        :start-after: .. summary-start
        :end-before: .. summary-end

.. toctree::
   :hidden:

   ../../reference/parameters/pmrelayed-prefix.rst

Examples
========

Relay side
----------

The relay forwards each raw message with a pmrelayed header. Octet-counted
framing is needed, as relayed messages may span several lines.

.. code-block:: rsyslog

   template(name="relayed" type="list") {
       constant(value="RLY1 {\"fromhost-ip\":\"")
       property(name="fromhost-ip" format="json")
       constant(value="\",\"fromhost\":\"")
       property(name="fromhost" format="json")
       constant(value="\",\"fromhost-port\":\"")
       property(name="fromhost-port" format="json")
       constant(value="\",\"timegenerated\":\"")
       property(name="timegenerated" dateFormat="rfc3339" format="json")
       constant(value="\"}")
       property(name="rawmsg")
   }

   action(
       type="omfwd"
       target="receiver.example.net"
       port="10514"
       protocol="tcp"
       tcp_framing="octet-counted"
       template="relayed"
   )

Receiver side
-------------

The receiver has a dedicated input and ruleset for the relay, with
pmrelayed first in the parser chain. The ruleset then calls the usual
ruleset, which sees the messages as if they had been received directly.

.. code-block:: rsyslog

   module(load="imtcp")
   module(load="pmrelayed")

   parser(name="relayed" type="pmrelayed" prefix="RLY1 ")

   ruleset(
       name="from-relay"
       parser=["relayed", "rsyslog.rfc5424", "rsyslog.rfc3164"]
       queue.type="LinkedList"
   ) {
       call RSYSLOG_DefaultRuleset
   }

   input(
       type="imtcp"
       port="10514"
       ruleset="from-relay"
       allowedSender=["192.0.2.10"]
       discardTruncatedMsg="on"
   )

Notes
=====

- **Trust**: pmrelayed believes the header. Anyone who can send to the
  input can set any sender address, time or variable. Use a dedicated
  input, restrict it to the relays with ``allowedSender`` or TLS
  authentication. Do not put pmrelayed in the parser chain of an input that
  receives messages from ordinary senders.
- **Parser order**: pmrelayed must come first in the parser chain. It asks
  the core for neither sanitization nor PRI parsing. Both are done on the
  message once pmrelayed has removed the header, right before the next
  parser.
- **Message size**: the header is part of the received message. The
  receiver's ``maxMessageSize`` must leave room for it, and
  ``discardTruncatedMsg="on"`` keeps imtcp from turning the rest of an
  oversized message into a new one without its header.
- **Prefix**: a prefix marks relayed messages. With the default empty
  prefix, any message that starts with a JSON object is treated as a
  relayed message.

See also
========

- :doc:`../parser`
- :doc:`omfwd`
- :doc:`imtcp`
