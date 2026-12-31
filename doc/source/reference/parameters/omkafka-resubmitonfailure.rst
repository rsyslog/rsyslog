.. SPDX-License-Identifier: Apache-2.0

.. _param-omkafka-resubmitonfailure:
.. _omkafka.parameter.module.resubmitonfailure:

resubmitOnFailure
=================

.. index::
   single: omkafka; resubmitOnFailure
   single: resubmitOnFailure

.. summary-start

Retry failed messages when Kafka becomes available.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omkafka`.

:Name: resubmitOnFailure
:Scope: action
:Type: boolean
:Default: action=off
:Required?: no
:Introduced: 8.28.0

Description
-----------

.. versionadded:: 8.28.0

If enabled, failed messages will be resubmitted automatically when Kafka can
send messages again.

**Messages that are too large.** A Kafka broker checks its size limit for the
whole batch. It refuses a batch with many small messages in the same way as one
large message. omkafka therefore sends each message of a refused batch again in a
batch of its own. Small messages are delivered this way. A message that is
refused alone is too large. It is not sent again, but written to :ref:`errorFile
<param-omkafka-errorfile>`, if this is set.

The number of attempts is limited: for a refused batch of *n* messages, the size
limit causes at most *n* further attempts, one for each message. Other errors,
for example an unreachable broker, are retried as usual. A message from a refused
batch is then still sent alone. A restart with :ref:`failedMsgFile
<param-omkafka-failedmsgfile>` starts this count again.

.. warning::

   Refused batches are a sign of a wrong configuration. Sending messages one by
   one is much slower than sending them in batches, and these messages arrive
   later than messages that were sent after them. If more than 10,000 messages
   wait to be sent alone, the action slows down: it waits for up to one second
   before it takes the next message. If none of them can be delivered, for
   example because the broker is down, the action goes on without waiting until
   more than 100,000 messages wait. Then it is suspended, and
   ``action.resumeRetryCount`` decides what happens to further messages. A message
   can arrive twice if the action is suspended this way and has its own queue. In
   a test, rsyslogd used about 0.9 GB of memory at this limit, including the
   messages in its queues.

   rsyslog reports refused batches as an error, at most once per minute and
   action.

   Without a queue of its own, the action also slows down the main queue and all
   actions behind it. So configure a queue for the action, for example
   ``queue.type="linkedList"``. The default ``queue.size`` of an action queue is
   small. If the queue is full for longer than ``queue.timeoutEnqueue``, new
   messages are lost. So set ``queue.size`` to the number of messages that can
   arrive while the action is slow or suspended.

   To avoid this, set ``message.max.bytes`` in :ref:`confParam
   <param-omkafka-confparam>` to no more than the limit of the broker
   (``message.max.bytes``) or of the topic (``max.message.bytes``). The library
   then builds only batches that fit, with and without compression. Larger
   messages go directly to ``errorFile``. Without ``errorFile``, only the error
   log mentions messages that are too large.

   With compression, a large message can still fit into the limit of the broker,
   because the broker checks the compressed size. ``message.max.bytes`` in
   ``confParam`` is compared with the uncompressed size and refuses such a
   message. To let the broker decide, set ``batch.size`` instead. It limits only
   batches of more than one message (needs a librdkafka that knows this
   setting).

At shutdown, messages that wait to be sent again are sent within
:ref:`closeTimeout <param-omkafka-closetimeout>`. The rest is lost, unless
:ref:`keepFailedMessages <param-omkafka-keepfailedmessages>` is enabled. An error
message names the number of these messages.

.. versionchanged:: 8.2702.0
   Before, all messages of a refused batch were sent again together, in most
   cases without end. The action then delivered few or no messages.

Action usage
------------

.. _param-omkafka-action-resubmitonfailure:
.. _omkafka.parameter.action.resubmitonfailure:
.. code-block:: rsyslog

   action(type="omkafka" broker="localhost:9092" topic="logs"
          resubmitOnFailure="on" errorFile="/var/log/omkafka-errors.json"
          confParam=["message.max.bytes=1000000"])

YAML usage
----------

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: omkafka
           broker: "localhost:9092"
           topic: "logs"
           resubmitOnFailure: "on"
           errorFile: "/var/log/omkafka-errors.json"
           confParam:
             - "message.max.bytes=1000000"

Notes
-----

- Originally documented as "binary"; uses boolean values.

See also
--------

See also :doc:`../../configuration/modules/omkafka`.

