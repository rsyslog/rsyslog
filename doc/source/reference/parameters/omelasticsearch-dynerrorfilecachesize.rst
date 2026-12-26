.. SPDX-License-Identifier: Apache-2.0

.. _param-omelasticsearch-dynerrorfilecachesize:
.. _omelasticsearch.parameter.module.dynerrorfilecachesize:

dynErrorFileCacheSize
=====================

.. index::
   single: omelasticsearch; dynErrorFileCacheSize
   single: dynErrorFileCacheSize

.. summary-start

Maximum number of error files kept open when `dynErrorFile` is enabled.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omelasticsearch`.

:Name: dynErrorFileCacheSize
:Scope: action
:Type: positive integer
:Default: action=10
:Required?: no
:Introduced: 8.2702.0

Description
-----------
Sets how many error files the action keeps open at the same time when
:ref:`param-omelasticsearch-dynerrorfile` is enabled. When another file is
needed and the cache is full, the least recently used file is closed. The
maximum is 1000; larger values are reduced to 1000 with a warning. The
parameter has no effect without ``dynErrorFile``.

It corresponds to omfile's ``dynaFileCacheSize``.

Action usage
------------
.. _param-omelasticsearch-action-dynerrorfilecachesize:
.. _omelasticsearch.parameter.action.dynerrorfilecachesize:
.. code-block:: rsyslog

   action(type="omelasticsearch" errorFile="esErrFile" dynErrorFile="on"
          dynErrorFileCacheSize="50")

YAML usage
----------
.. code-block:: yaml

   actions:
     - type: omelasticsearch
       errorFile: esErrFile
       dynErrorFile: "on"
       dynErrorFileCacheSize: 50

See also
--------
- :ref:`param-omelasticsearch-dynerrorfile`
- :doc:`../../configuration/modules/omelasticsearch`
