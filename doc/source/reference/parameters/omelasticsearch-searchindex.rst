.. SPDX-License-Identifier: Apache-2.0

.. _param-omelasticsearch-searchindex:
.. _omelasticsearch.parameter.module.searchindex:

searchIndex
===========

.. index::
   single: omelasticsearch; searchIndex
   single: searchIndex

.. summary-start

Elasticsearch index where events are written.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omelasticsearch`.

:Name: searchIndex
:Scope: action
:Type: word
:Default: action=system
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------
Name of the target Elasticsearch index. When unset it defaults to `system`.

In non-bulk mode, when dynSearchIndex is on, the rendered index name is
percent-encoded before it is placed in the request URL, so message-derived
text cannot change the URL structure; a value that renders to exactly `.`
or `..` is rejected. A static searchIndex value is used exactly as
configured and is not encoded, so pre-encoded values (for example
Elasticsearch date math names) keep working.

Action usage
------------
.. _param-omelasticsearch-action-searchindex:
.. _omelasticsearch.parameter.action.searchindex:
.. code-block:: rsyslog

   action(type="omelasticsearch" searchIndex="...")

See also
--------
See also :doc:`../../configuration/modules/omelasticsearch`.
