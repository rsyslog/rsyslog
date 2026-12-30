.. SPDX-License-Identifier: Apache-2.0

**************
script_error()
**************

Purpose
=======

script_error()

Returns the error state of functions that support it. C-Developers note that this
is similar to ``errno`` under Linux. The error state corresponds to the function
immediately called before. The next function call overrides it.

Right now, the value 0 means that the previous functions succeeded, any other
value that it failed. In the future, we may have more fine-grain error codes.

Function descriptions mention if a function supports error state information. If not,
the function call will always set ``script_error()`` to 0.

At the start of each message the error state is 0. It is kept when the script
calls another ruleset.

.. versionchanged:: 8.2702.0
   Before, ``script_error()`` could return the error of the previous message if
   it was called before any other function.

.. warning::

   Call ``script_error()`` directly after the function that you want to check. If
   another function runs in between, an error stays unnoticed.


Example
=======

The following example shows that script_error() only needs to be called and does
not need any parameters.

.. code-block:: none

   script_error()

