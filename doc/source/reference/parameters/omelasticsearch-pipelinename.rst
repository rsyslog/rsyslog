.. SPDX-License-Identifier: Apache-2.0

.. _param-omelasticsearch-pipelinename:
.. _omelasticsearch.parameter.module.pipelinename:

pipelineName
============

.. index::
   single: omelasticsearch; pipelineName
   single: pipelineName

.. summary-start

Ingest pipeline to run before indexing.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omelasticsearch`.

:Name: pipelineName
:Scope: action
:Type: word
:Default: action=none
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------
Adds an ingest pipeline name to the request so events are pre-processed before indexing. By default no pipeline is used.

In non-bulk mode, when dynPipelineName is on, the rendered pipeline name
is percent-encoded before it is placed in the request URL as the
`pipeline` query value. A static pipelineName value is used exactly as
configured and is not encoded.

Action usage
------------
.. _param-omelasticsearch-action-pipelinename:
.. _omelasticsearch.parameter.action.pipelinename:
.. code-block:: rsyslog

   action(type="omelasticsearch" pipelineName="...")

See also
--------
See also :doc:`../../configuration/modules/omelasticsearch`.
