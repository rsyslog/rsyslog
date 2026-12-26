.. SPDX-License-Identifier: Apache-2.0

.. _param-ommail-smtp-timeout:
.. _ommail.parameter.input.smtp-timeout:

smtp.timeout
============

.. index::
   single: ommail; smtp.timeout
   single: smtp.timeout

.. summary-start

Maximum number of seconds one SMTP session may take before ommail closes
the connection and the action retries the message; ``0`` means no limit.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/ommail`.

:Name: smtp.timeout
:Scope: input
:Type: non-negative integer
:Default: input=60
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Applies to ``mode="smtp"``; ``mode="sendmail"`` ignores it. The limit covers
the whole SMTP session of one mail, from the start of the TCP connect up to
the reply to ``QUIT``. A server that stops answering, or that answers very
slowly, can therefore not block the action without limit. When the time is
used up, ommail logs an error and closes the connection. The action is then
suspended and retried as configured with the ``action.resume*`` parameters,
unless the server had already accepted the mail.

.. versionchanged:: 8.2702.0

   Before this version, ommail waited for the server without limit. After an
   update, a mail server that needs more than 60 seconds for one session
   causes retries. If such a server accepted the mail but answered too late,
   the mail can arrive more than once. This can happen with servers that
   scan the content before they answer (:rfc:`5321` allows a server up to 10
   minutes for the final reply). If your server is that slow, set a higher
   value such as ``smtp.timeout="600"``, or ``smtp.timeout="0"`` to wait
   without limit as before.

Legacy ``:ommail:`` actions also use the default of 60 seconds. There is no
legacy directive to change it; use an ``action()`` statement with
``smtp.timeout`` instead.

Input usage
-----------
.. _ommail.parameter.input.smtp-timeout-usage:

.. code-block:: rsyslog

   module(load="ommail")
   action(
       type="ommail"
       server="mail.example.net"
       port="25"
       smtp.timeout="120"
       mailFrom="sender@example.net"
       mailTo="rcpt@example.net"
   )

YAML usage
----------
.. code-block:: yaml

   actions:
     - type: ommail
       server: "mail.example.net"
       port: "25"
       smtp.timeout: "120"
       mailfrom: "sender@example.net"
       mailto: "rcpt@example.net"

See also
--------
See also :doc:`../../configuration/modules/ommail`.
