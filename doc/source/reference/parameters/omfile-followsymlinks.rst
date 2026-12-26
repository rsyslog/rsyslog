.. SPDX-License-Identifier: Apache-2.0

.. _param-omfile-followsymlinks:
.. _omfile.parameter.module.followsymlinks:

followSymlinks
==============

.. index::
   single: omfile; followSymlinks
   single: followSymlinks

.. summary-start

Controls whether omfile follows a symbolic link in the final output path
component, and links of other users in the whole path.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/omfile`.

:Name: followSymlinks
:Scope: module, action
:Type: boolean
:Default: depends on ``global(compatibility.defaults.secure=...)``
:Required?: no
:Introduced: 8.2608.0

Description
-----------

When set to ``on``, omfile keeps the historic behavior and follows a symbolic
link if the final component of the configured output path is a symlink. When
set to ``off``, omfile opens the final path component with ``O_NOFOLLOW`` where
the platform supports it, so a symlinked output file is rejected instead of
being followed.

If the parameter is not configured explicitly, the default follows
``global(compatibility.defaults.secure=...)``:

- ``strict``: do not follow the final output path component.
- ``warn``: follow the symlink and emit a warning when the final output path
  component is a symlink.
- ``backward-compatible``: follow the symlink without a warning.

Setting this parameter to ``off`` rejects every symlink in the final path
component. It does not reject every symlink in parent directories.

Symlinks of other users
~~~~~~~~~~~~~~~~~~~~~~~

If rsyslogd runs as root, an account that may write to a log directory, for
example the one set with ``dirOwner``, can use a symlink there to direct the
output of root to any other file. So the setting also applies to symlinks
anywhere in the output path that do not belong to root, or that have more than
one name (hard links):

- ``on``: they are followed without a warning. The same applies if the parameter
  is not set and the global default is ``backward-compatible``.
- not set, global default ``warn``: they are followed, as in older versions, and
  rsyslogd logs a warning.
- ``off``, or not set and the global default is ``strict``: they are not followed,
  also when missing directories are created. The message is not written, and
  rsyslogd logs an error.

The warning and the error name the action, the path, the link, its owner, the
reason and the solutions. Each link is reported once per action, and at most ten
links are reported in ten minutes. There is no further error for each
message that is not written because of a refused link. If rsyslogd does not run as root, for example
after dropping privileges, links in directories are not checked.

To solve such a report, do one of the following:

- Configure the real path instead of the link.
- Give the link to root, see below.
- Set ``followSymlinks="on"`` in the action if you trust all users that can change
  the path.

Links created by root, for example to place ``/var/log/remote`` on another disk,
are followed in each mode, except as output file itself with ``off`` or
``strict``. A link that belongs to another account can be given to root
with ``chown -h root <link>``. Do this only if the directory that contains the
link belongs to root as well. Check the owner with
``ls -l`` afterwards: some versions of uutils coreutils, for example 0.8.0 in
Ubuntu 26.04, change the target instead if it is a directory. Use ``gnuchown -h``
there. On network file systems that map root to another
user, such as NFS with ``root_squash``, links created by root may not belong to
root.

The owner of a link does not show who put it into a directory. An account that may
write to a directory with a link of root can move this link to another directory in
which it may write, unless the sticky bit is set. It cannot change the text of the
link, but a relative link leads to another place after it was moved. So keep links
of root in directories that only root can change.

If links are refused and the path contains a link of root, the check needs several
system calls each time a file is opened. This matters only if files are opened very often, that is, if
``dynaFileCacheSize`` (default 10) is smaller than the number of files in use. If
a file is opened for every message, the throughput can drop to half or less. In
this case increase the cache size or use the real path instead of the link.

.. warning::

   If links of other users are followed, which is the default, every account that may write to a directory in the output
   path can direct the output of root to any file on the system, or have new
   files and directories created and given to ``fileOwner`` or ``dirOwner``. Keep
   this default, or ``followSymlinks="on"``, only if all these directories can be
   changed by root alone or by accounts that you trust. Otherwise use ``strict`` or
   ``followSymlinks="off"``.

.. versionchanged:: 8.2702.0
   Before, ``off`` and ``strict`` only checked the final component, and there was
   no warning about links of other users.

Action usage
------------

.. _param-omfile-action-followsymlinks:
.. _omfile.parameter.action.followsymlinks:
.. code-block:: rsyslog

   action(type="omfile" file="/var/log/app.log" followSymlinks="off")

Module usage
------------

.. code-block:: rsyslog

   module(load="builtin:omfile" followSymlinks="off")

YAML usage
----------

.. code-block:: yaml

   rulesets:
     - name: main
       actions:
         - type: omfile
           file: "/var/log/app.log"
           followSymlinks: "off"

See also
--------

See also :doc:`../../configuration/modules/omfile`.
