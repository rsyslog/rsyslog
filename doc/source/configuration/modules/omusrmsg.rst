.. SPDX-License-Identifier: Apache-2.0

**********************
omusrmsg: notify users
**********************

===========================  ===========================================================================
**Module Name:**             **omusrmsg**
**Author:**                  `Rainer Gerhards <https://rainer.gerhards.net/>`_ <rgerhards@adiscon.com>
===========================  ===========================================================================


Purpose
=======

This module permits to send log messages to the user terminal. This is a
built-in module so it doesn't need to be loaded.


Configuration Parameters
========================

.. note::

   Parameter names are case-insensitive.


Action Parameters
-----------------

Users
^^^^^

.. csv-table::
   :header: "type", "default", "mandatory", "|FmtObsoleteName| directive"
   :widths: auto
   :class: parameter-table

   "string", "none", "yes", "none"

The name of the users to send data to.


Template
^^^^^^^^

.. csv-table::
   :header: "type", "default", "mandatory", "|FmtObsoleteName| directive"
   :widths: auto
   :class: parameter-table

   "word", "WallFmt/StdUsrMsgFmt", "no", "none"

Template to user for the message. Default is WallFmt when parameter users is
"*" and StdUsrMsgFmt otherwise.


RateLimit.Interval
^^^^^^^^^^^^^^^^^^

.. csv-table::
   :header: "type", "default", "mandatory", "|FmtObsoleteName| directive"
   :widths: auto
   :class: parameter-table

   "integer", "0", "no", "none"

The rate-limiting interval in seconds. A value of 0 turns off rate-limiting.
Set it together with ``ratelimit.burst`` to control how many messages can be
forwarded per interval.


RateLimit.Burst
^^^^^^^^^^^^^^^

.. csv-table::
   :header: "type", "default", "mandatory", "|FmtObsoleteName| directive"
   :widths: auto
   :class: parameter-table

   "integer", "200", "no", "none"

Maximum number of messages that can be emitted within the
``ratelimit.interval``. This setting is only relevant if
``ratelimit.interval`` is not 0.


RateLimit.Name
^^^^^^^^^^^^^^

.. include:: ../../reference/parameters/omusrmsg-ratelimit-name.rst
   :start-after: .. summary-start
   :end-before: .. summary-end


Control Characters
==================

Terminals act on control characters, so message content must not be able to
deliver them. The C0 set, which includes ESC, is escaped when a message is
received, unless ``parser.escapeControlCharactersOnReceive`` is turned off
(see :doc:`global configuration </rainerscript/global>`). That escaping does
not cover the C1 set (U+0080 to U+009F), which terminals treat like ESC
sequences; U+009B, for example, is CSI. omusrmsg therefore replaces these
characters by ``?`` in the text it writes to a terminal: every UTF-8 encoded
C1 character (two question marks), and every byte 0x80 to 0x9F that is not
part of a well-formed UTF-8 sequence. Other UTF-8 text is written unchanged.
Messages in other outputs are not affected.

.. note::

   The replacement assumes UTF-8 text. Legacy multi-byte encodings that use
   the bytes 0x80 to 0x9F for regular characters, for example GBK or
   Shift_JIS, lose these characters in user messages. A terminal that runs
   an 8-bit character set still interprets such bytes inside well-formed
   UTF-8 sequences; turn on ``parser.escape8BitCharactersOnReceive`` if
   that matters in your environment.


Examples
========

Write emergency messages to all users
-------------------------------------

The following command writes emergency messages to all users

.. code-block:: none

   action(type="omusrmsg" users="*")

