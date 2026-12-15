.. SPDX-License-Identifier: Apache-2.0

.. meta::
   :description: Add HTTP response status, body and batch index to omhttp retry messages.
   :keywords: rsyslog, omhttp, retry.addmetadata, response

.. _param-omhttp-retry-addmetadata:
.. _omhttp.parameter.input.retry-addmetadata:

retry.addmetadata
=================

.. index::
   single: omhttp; retry.addmetadata
   single: retry.addmetadata

.. summary-start

Adds HTTP response metadata to ``$!omhttp!response`` for messages handled by the retry logic.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omhttp`.

:Name: retry.addmetadata
:Scope: input
:Type: boolean
:Default: input=off
:Required?: no
:Introduced: Not specified

Description
-----------
Each retry message receives the HTTP status in ``code``, its position in
the batch in ``batch_index`` and up to 4096 bytes of the response in
``body``. When omhttp shortens the body, it sets ``body_truncated`` to
true and avoids splitting a UTF-8 character. This limit applies only to
retry metadata. It leaves the error file unchanged.

Input usage
-----------
.. _omhttp.parameter.input.retry-addmetadata-usage:

.. code-block:: rsyslog

   module(load="omhttp")

   action(
       type="omhttp"
       retry="on"
       retryRuleSet="rs_omhttp_retry"
       retryAddMetadata="on"
   )

See also
--------
See also :doc:`../../configuration/modules/omhttp`.
