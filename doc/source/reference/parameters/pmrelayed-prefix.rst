.. SPDX-License-Identifier: Apache-2.0

.. _param-pmrelayed-prefix:
.. _pmrelayed.parameter.parser.prefix:

prefix
======

.. meta::
   :description: Fixed text that must come right before the JSON header of a relayed message, as a protocol marker.
   :keywords: rsyslog, pmrelayed, prefix, parser, relay

.. index::
   single: pmrelayed; prefix
   single: prefix

.. summary-start

Sets a fixed text that must come right before the JSON header of a relayed
message.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/pmrelayed`.

:Name: prefix
:Scope: parser
:Type: string
:Default: parser=""
:Required?: no
:Introduced: 8.2702.0

Description
-----------
The prefix is a protocol marker for relayed messages. The raw message must
start with exactly this text, followed at once by the JSON header. A message
that does not start with it is passed on unchanged to the next parser after
a single comparison. The prefix is removed together with the header.

With the default empty prefix, any message that starts with a JSON object is
treated as a relayed message.

Parser usage
------------

.. _param-pmrelayed-parser-prefix:
.. _pmrelayed.parameter.parser.prefix-usage:

RainerScript:

.. code-block:: rsyslog

   parser(name="relayed" type="pmrelayed" prefix="RLY1 ")

YAML:

.. code-block:: yaml

   parsers:
     - name: relayed
       type: pmrelayed
       prefix: "RLY1 "

See also
--------
See also :doc:`../../configuration/modules/pmrelayed`.
