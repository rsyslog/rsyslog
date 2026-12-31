.. SPDX-License-Identifier: Apache-2.0

.. index:: ! imuxsock; RateLimit.Name

.. _param-imuxsock-ratelimit-name:

RateLimit.Name
==============

.. summary-start

**Default:** none

**Type:** string

**Description:**

Sets the name of the rate limit to use for this socket. This allows multiple sockets to share
the same rate limiting configuration (and state). The name refers to a :doc:`global rate limit
object <../../rainerscript/configuration_objects/ratelimit>` defined in the configuration.

**Note:** This parameter is mutually exclusive with ``ratelimit.interval`` and
``ratelimit.burst``. If ``ratelimit.name`` is specified, local per-socket limits cannot be
defined and any attempt to do so will result in an error (and the named rate limit will be used).

The severity threshold also comes from the named rate limit (its ``severity`` setting).
``ratelimit.severity`` is ignored while ``ratelimit.name`` is set.

.. versionadded:: 8.2602.0

.. versionchanged:: 8.2702.0
   Earlier versions applied ``ratelimit.severity`` (default 1) to the named rate
   limit itself, which changed the threshold for every input that shares it.
   Without ``severity`` in the named rate limit, the threshold is now 0, so
   messages with the severity ``emerg`` are limited, too. Set ``severity="1"``
   there to exempt them as before.

.. summary-end
