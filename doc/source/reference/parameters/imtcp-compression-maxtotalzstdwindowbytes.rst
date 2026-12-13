.. SPDX-License-Identifier: Apache-2.0

.. _param-imtcp-compression-maxtotalzstdwindowbytes:
.. _imtcp.parameter.input.compression-maxtotalzstdwindowbytes:

.. meta::
   :description: Reference for the imtcp compression.maxTotalZstdWindowBytes parameter.
   :keywords: rsyslog, imtcp, compression.maxTotalZstdWindowBytes, zstd, decoder window, memory limit

compression.maxTotalZstdWindowBytes
===================================

.. index::
   single: imtcp; compression.maxTotalZstdWindowBytes
   single: compression.maxTotalZstdWindowBytes

.. summary-start

Limits aggregate advertised zstd decoder-window bytes across active sessions
for one ``imtcp`` listener.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imtcp`.

:Name: compression.maxTotalZstdWindowBytes
:Scope: input/module
:Type: integer
:Default: 67108864 (64 MiB)
:Required?: no
:Introduced: 8.2608.0

Description
-----------

``compression.maxTotalZstdWindowBytes`` limits the sum of advertised zstd
decoder-window sizes retained by active compressed sessions on one ``imtcp``
listener. It applies only when ``compression.mode="stream:always"`` and
``compression.driver="zstd"`` are active. A frame whose reservation would
exceed the limit is rejected and its session is closed without affecting
already admitted sessions. For a finite budget, each session can reserve at
most half of that budget (32 MiB by default). Set the listener budget to
at least twice the largest expected window size.

.. versionchanged:: 8.2702.0
   Before, one session could use the whole budget. If a sender needs a window
   of more than 32 MiB (for example zstd with ``--long=26`` or more), its
   session is now closed with an error message until the budget is raised.

The default is ``67108864`` bytes (64 MiB). Set the value to ``0`` only when
unlimited aggregate decoder-window memory is explicitly required. This setting
is independent of
:ref:`param-imtcp-compression-maxdecompressedbytesperreceive`, which limits
decompressed output from one TCP receive operation.

The secure-default policy controls explicit unlimited values:

- ``compatibility.defaults.secure="backward-compatible"`` and
  ``compatibility.defaults.secure="warn"`` use the finite default when the
  parameter is omitted. Both accept an explicit ``0`` for compatibility.
- ``compatibility.defaults.secure="strict"`` requires an explicitly configured
  positive value and rejects omitted or explicit-zero values.

The accounting uses the window size declared by each zstd frame. It bounds the
dominant retained decoder-window allocation, but does not attempt to account
for every byte of decoder bookkeeping or unrelated per-connection memory.

RainerScript usage
------------------

.. code-block:: rsyslog

   input(
       type="imtcp"
       address="127.0.0.1"
       port="514"
       compression.mode="stream:always"
       compression.driver="zstd"
       compression.maxTotalZstdWindowBytes="536870912"
   )

YAML usage
----------

.. code-block:: yaml

   inputs:
     - type: imtcp
       address: "127.0.0.1"
       port: "514"
       compression.mode: "stream:always"
       compression.driver: "zstd"
       compression.maxTotalZstdWindowBytes: "536870912"

The same parameter may be placed on ``module(load="imtcp" ...)`` or its YAML
module entry to provide an explicitly configured default inherited by inputs.

See also
--------

See also :ref:`param-imtcp-compression-mode`,
:ref:`param-imtcp-compression-driver`,
:ref:`param-imtcp-compression-maxdecompressedbytesperreceive`, and
:doc:`../../configuration/modules/imtcp`.
