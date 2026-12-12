.. SPDX-License-Identifier: Apache-2.0

.. _param-omudpspoof-sourcetemplate:
.. _omudpspoof.parameter.action.sourcetemplate:

sourceTemplate
==============

.. index::
   single: omudpspoof; sourceTemplate
   single: sourceTemplate

.. summary-start

Names the template that provides the spoofed source IP address for sent messages.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omudpspoof`.

:Name: sourceTemplate
:Scope: action
:Type: word
:Default: RSYSLOG_omudpspoofDfltSourceTpl
:Required?: no
:Introduced: 5.1.3

Description
-----------
This is the name of the template that contains a numerical IP address that is to be used as the source system IP address. While it may often be a constant value, it can be generated as usual via the property replacer, as long as it is a valid IPv4 address. If not specified, the built-in default template RSYSLOG_omudpspoofDfltSourceTpl is used. This template is defined as follows:

.. code-block:: rsyslog

   template(name="RSYSLOG_omudpspoofDfltSourceTpl" type="string" string="%fromhost-ip%")

So in essence, the default template spoofs the address of the system the message was received from. This is considered the most important use case.

If the template does not yield a valid IPv4 address (for example, because the message was received over IPv6), the message is discarded and an error is logged. The error is logged once and then suppressed until a valid source address is seen again.

Action usage
------------
.. _param-omudpspoof-action-sourcetemplate:
.. _omudpspoof.parameter.action.sourcetemplate-usage:

.. code-block:: rsyslog

   template(name="spoofaddr" type="string" string="192.0.2.100")
   action(type="omudpspoof" target="192.0.2.1" sourceTemplate="spoofaddr")

Legacy names (for reference)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Historic names/directives for compatibility. Do not use in new configs.

.. _omudpspoof.parameter.legacy.actionomudpspoofsourcenametemplate:

- $ActionOMUDPSpoofSourceNameTemplate — maps to sourceTemplate (status: legacy)

.. index::
   single: omudpspoof; $ActionOMUDPSpoofSourceNameTemplate
   single: $ActionOMUDPSpoofSourceNameTemplate

See also
--------
See also :doc:`../../configuration/modules/omudpspoof`.
