.. SPDX-License-Identifier: Apache-2.0

.. _param-omelasticsearch-searchtype:
.. _omelasticsearch.parameter.module.searchtype:

searchType
==========

.. index::
   single: omelasticsearch; searchType
   single: searchType

.. summary-start

Elasticsearch type to use; empty string omits the type.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omelasticsearch`.

:Name: searchType
:Scope: action
:Type: word
:Default: action=events
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------
Specifies the document type. Set to an empty string to omit the type which is required for Elasticsearch 7 and later.

In non-bulk mode, when dynSearchType is on, the rendered type is
percent-encoded before it is placed in the request URL, so message-derived
text cannot change the URL structure; a value that renders to exactly `.`
or `..` is rejected. A static searchType value is used exactly as configured
and is not encoded.

Action usage
------------
.. _param-omelasticsearch-action-searchtype:
.. _omelasticsearch.parameter.action.searchtype:
.. code-block:: rsyslog

   action(type="omelasticsearch" searchType="...")

See also
--------
See also :doc:`../../configuration/modules/omelasticsearch`.
