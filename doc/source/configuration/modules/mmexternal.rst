.. SPDX-License-Identifier: Apache-2.0

********************************************************************
mmexternal: Support module for external message modification plugins
********************************************************************

===========================  ===========================================================================
**Module Name:**             **mmexternal**
**Author:**                  `Rainer Gerhards <https://rainer.gerhards.net/>`_ <rgerhards@adiscon.com>
**Available since:**         8.3.0
===========================  ===========================================================================

Purpose
=======

This module permits to integrate external message modification plugins
into rsyslog.

For details on the interface specification, see rsyslog's source in the
./plugins/external/INTERFACE.md.

Each reply from the external program must be a single line. Its length is
limited to six times the larger of the request length and
``maxMessageSize``, plus 4 KiB, which leaves room for JSON escaping of the
message content. A program that sends a longer reply is restarted, and the
current message continues unmodified (see
:ref:`param-mmexternal-errorfile` to record such messages).

.. versionchanged:: 8.2702.0
   The reply limit was ``maxMessageSize`` before, so valid replies with
   escaped characters could be rejected.

Configuration Parameters
========================

.. note::

   Parameter names are case-insensitive; camelCase is recommended for
   readability.

Action Parameters
-----------------

.. list-table::
   :widths: 30 70
   :header-rows: 1

   * - Parameter
     - Summary
   * - :ref:`param-mmexternal-binary`
     - .. include:: ../../reference/parameters/mmexternal-binary.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-interface-input`
     - .. include:: ../../reference/parameters/mmexternal-interface-input.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-interface-output`
     - .. include:: ../../reference/parameters/mmexternal-interface-output.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-output`
     - .. include:: ../../reference/parameters/mmexternal-output.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-responsetimeout`
     - .. include:: ../../reference/parameters/mmexternal-responsetimeout.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-forcesingleinstance`
     - .. include:: ../../reference/parameters/mmexternal-forcesingleinstance.rst
        :start-after: .. summary-start
        :end-before: .. summary-end
   * - :ref:`param-mmexternal-errorfile`
     - .. include:: ../../reference/parameters/mmexternal-errorfile.rst
        :start-after: .. summary-start
        :end-before: .. summary-end

.. toctree::
   :hidden:

   ../../reference/parameters/mmexternal-binary
   ../../reference/parameters/mmexternal-interface-input
   ../../reference/parameters/mmexternal-interface-output
   ../../reference/parameters/mmexternal-output
   ../../reference/parameters/mmexternal-responsetimeout
   ../../reference/parameters/mmexternal-forcesingleinstance
   ../../reference/parameters/mmexternal-errorfile


Example
=======

The following config file snippet is used to write execute an external
message modification module ``mmexternal.py``. Note that the path to the
module is specified here. This is necessary if the module is not in the
default search path.

.. code-block:: none

   module (load="mmexternal") # needs to be done only once inside the config

   action(type="mmexternal" binary="/path/to/mmexternal.py")
