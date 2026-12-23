.. SPDX-License-Identifier: Apache-2.0

.. _param-fmhttp-maxreplysize:
.. _fmhttp.parameter.maxreplysize:

maxReplySize
============

.. index::
   single: fmhttp; maxReplySize
   single: maxReplySize

.. summary-start

Largest reply body that the ``http_request()`` function accepts.

.. summary-end

This parameter applies to the ``fmhttp`` module, which provides
:doc:`../../rainerscript/functions/mo-http_request`.

:Name: maxReplySize
:Scope: module
:Type: size
:Default: 16m
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Sets the largest reply body ``http_request()`` accepts, between ``1`` and
``16m``. The default of ``16m`` matches the previous fixed limit, so existing
configurations behave as before. Lower the value when replies are known to be
small, to bound the memory a single request can use.

The limit is independent of the global ``maxMessageSize``.

Module usage
------------
.. _fmhttp.parameter.maxreplysize-usage:

RainerScript:

.. code-block:: rsyslog

   module(load="fmhttp" maxReplySize="64k")

YAML:

.. code-block:: yaml

   modules:
     - load: fmhttp
       maxReplySize: 64k

See also
--------
See also the :doc:`http_request() function documentation
<../../rainerscript/functions/mo-http_request>`.
