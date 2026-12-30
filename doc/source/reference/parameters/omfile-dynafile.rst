.. SPDX-License-Identifier: Apache-2.0

.. _param-omfile-dynafile:
.. _omfile.parameter.module.dynafile:

dynaFile
========

.. index::
   single: omfile; dynaFile
   single: dynaFile

.. summary-start

For each message, the file name is generated based on the given
template.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omfile`.

:Name: dynaFile
:Scope: action
:Type: string
:Default: action=none
:Required?: no
:Introduced: at least 8.x, possibly earlier

Description
-----------

For each message, the file name is generated based on the given
template. Then, this file is opened. As with the *file* property,
data is appended if the file already exists. If the file does not
exist, a new file is created. The template given in "templateName"
is just a regular :doc:`rsyslog template <../../configuration/templates>`, so
you have full control over how to format the file name.

To avoid path traversal attacks, *you must make sure that the template
properly escapes every message-derived path component*. In string
templates, use the *secpath-replace* property replacer option. In list
templates, use ``securePath="replace"`` on the corresponding
``property()`` statements. Apply this to all fields that can come from
the message or sender, such as ``HOSTNAME``, ``programname``,
``APP-NAME``, or parsed variables. Keep fixed directory separators in
constant text.

.. warning::

   Using message fields in a file name without escaping is a risk. The sender
   of a message then decides part of the path. This mode exists because
   existing installations depend on it. If you use it, you accept that risk.
   In the default mode, ``global(compatibility.defaults.secure="warn")``,
   rsyslogd logs a warning at startup, so that everybody who uses it is
   informed.

The path check described below is only an additional safety net. It is not
meant to catch every special case, and it is not extended further. It compares
the text of the path, but the filesystem decides where a path leads. Such
checks can never be complete: PHP's ``open_basedir`` is a known example of a
similar restriction that was bypassed many times. Expect that there are tricks
to get around it. We make no larger corrections to it, because they would add
complexity to a mode that we do not recommend. Do not rely on the check for
untrusted fields. Use ``secpath-replace``, ``securePath="replace"`` or
``global(compatibility.defaults.secure="strict")`` instead.

Ways around the check are a known limit of this mode. We do not handle them as
security issues. If an attack works in spite of escaping or ``strict``, please
report it.

By default, omfile also performs lexical containment checks for dynafile
paths. The rendered path must remain below the fixed leading directory
prefix that was configured in the dynafile template. This blocks remote
path traversal through components such as ``..`` or unexpected leading
slashes in message-derived fields, but it is not a filesystem sandbox. It
does not protect against symlinks, bind mounts, time-of-check/time-of-use
races, or malicious local filesystem state. For untrusted inputs,
``secpath-replace`` or ``securePath="replace"`` remains the strongest
recommended pattern.

omfile opens the normalized path, the same one it checked, and creates
missing parent directories only along that path. A rendered name equal
to the fixed directory itself is rejected, and a name that ends in ``/``,
``/.`` or ``/..`` keeps naming a directory, so no regular file is created
for it.

Up to version 8.2612, omfile opened the rendered name instead. This makes a
difference for a template with ``..`` in its fixed text after a symbolic link.
For example, if ``/log/link`` is a symbolic link, a file name that begins with
``/log/link/../`` was created next to the target of the link. It is now created
in ``/log``. Escaped fields do not change this. Write the real directory into
the template instead.

Backward-compatibility change
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Templates without a fixed leading directory do not provide a base that omfile
can check against. This applies to opaque legacy templates (subtree and
plugin/string-generator templates) and to string and list templates whose
first entry is a property or whose constant prefix contains no ``/``, for
example ``%msg%`` or ``log-%HOSTNAME%``. They remain supported, but a fallback
guard rejects output paths that are absolute or lexically escape through
``..``. Relative paths resolve against the rsyslogd working directory, which is
the filesystem root unless rsyslogd was started with ``-C`` (or the legacy
``-u 2``). While it is the filesystem root, the fallback guard also rejects
relative paths, because they could select any location; the first rejection per action is
logged. rsyslogd warns at startup about such templates. Start them with a
fixed directory instead.

A template that starts with ``/`` followed directly by a property, such as
``/%msg%``, has the filesystem root as its fixed base. It accepts any absolute
path by design; use it only when the property is trusted or escaped.

The fallback guard deliberately changes the historical behavior of affected
legacy configurations. To preserve such a configuration temporarily, set
:ref:`param-omfile-dynafile-dangerouspermitpathescape` to ``on`` on the
affected action (or module). That opt-in disables the guard for that action;
use it only with trusted path data.

.. code-block:: rsyslog

   template(name="DynFile" type="string"
            string="/var/log/hosts/%HOSTNAME:::secpath-replace%/%programname:::secpath-replace%.log")

   template(name="DynFileList" type="list") {
     constant(value="/var/log/hosts/")
     property(name="hostname" securePath="replace")
     constant(value="/")
     property(name="programname" securePath="replace")
     constant(value=".log")
   }

When ``global(compatibility.defaults.secure="strict")`` is active,
dynafile templates default fields without explicit secure path handling
to ``secpath-replace``.  The ``warn`` setting keeps the historical
default and emits a warning for dynafile templates that need an explicit
``securepath`` or ``secpath-*`` option.  The ``backward-compatible``
setting keeps the historical default silently.

If the same template is used both for ``dynaFile`` and for non-dynafile
output, rsyslog emits a warning.  In strict mode the secure dynafile
default still applies to that shared template.  Use separate templates
when non-dynafile output must preserve literal slashes.

Either file or dynaFile can be used, but not both. If both are given,
dynaFile will be used.

A cache of recent files is kept. Note
that this cache can consume quite some memory (especially if large
buffer sizes are used). Files are kept open as long as they stay
inside the cache.
Files are removed from the cache when a HUP signal is sent, the
*closeTimeout* occurs, or the cache runs out of space, in which case
the least recently used entry is evicted.

Action usage
------------

.. _param-omfile-action-dynafile:
.. _omfile.parameter.action.dynafile:
.. code-block:: rsyslog

   action(type="omfile" dynaFile="...")

See also
--------

See also :doc:`../../configuration/modules/omfile`.
