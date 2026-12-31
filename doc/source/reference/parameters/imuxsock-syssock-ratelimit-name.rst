.. SPDX-License-Identifier: Apache-2.0

.. index:: ! imuxsock; SysSock.RateLimit.Name

.. _param-imuxsock-syssock-ratelimit-name:

SysSock.RateLimit.Name
======================

.. summary-start

**Default:** none

**Type:** string

**Description:**

Sets the name of the rate limit to use for the system log socket. The name refers to a
:doc:`global rate limit object <../../rainerscript/configuration_objects/ratelimit>` defined in
the configuration.

**Note:** This parameter is mutually exclusive with ``syssock.ratelimit.interval`` and
``syssock.ratelimit.burst``. If ``syssock.ratelimit.name`` is specified, local limits cannot be
defined and any attempt to do so will result in an error (and the named rate limit will be used).

The severity threshold also comes from the named rate limit (its ``severity`` setting).
``syssock.ratelimit.severity`` is ignored while ``syssock.ratelimit.name`` is set.

.. versionadded:: 8.2602.0

.. versionchanged:: 8.2702.0
   Earlier versions applied ``syssock.ratelimit.severity`` (default 1) to the named rate
   limit itself, which changed the threshold for every input that shares it.
   Without ``severity`` in the named rate limit, the threshold is now 0, so
   messages with the severity ``emerg`` are limited, too. Set ``severity="1"``
   there to exempt them as before.

.. summary-end
