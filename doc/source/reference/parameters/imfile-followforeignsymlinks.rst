.. SPDX-License-Identifier: Apache-2.0

.. _param-imfile-followforeignsymlinks:
.. _imfile.parameter.module.followforeignsymlinks:
.. _imfile.parameter.followforeignsymlinks:

followForeignSymlinks
=====================

.. index::
   single: imfile; followForeignSymlinks
   single: followForeignSymlinks

.. summary-start

Controls whether imfile follows symbolic links that another user account has
created for files it does not own.

.. summary-end

This parameter applies to :doc:`../../configuration/modules/imfile`.

:Name: followForeignSymlinks
:Scope: module
:Type: boolean
:Default: module=on with a warning (off in strict mode, see below)
:Required?: no
:Introduced: 8.2702.0

Description
-----------
imfile can monitor directories in which other accounts create files. Such an
account can also create a symbolic link there that leads to a file which only
root or the rsyslog user may read. If imfile followed every link, the content of
that file would be written to the logs.

If the parameter is not set,
``global(compatibility.defaults.secure=...)`` decides:

- ``warn`` (default): every link is followed, as in older versions. If rsyslogd
  runs as root, it logs a warning about each link that ``strict`` would refuse.
- ``strict``: the same as ``off``, whatever user rsyslogd runs as.
- ``backward-compatible``: the same as ``on``.

With ``on``, every link is followed without a warning. With ``off``, imfile
follows a symbolic link only if it belongs to

- root,
- the user that rsyslogd runs as, or
- the owner of the file or directory the link points to.

This applies to each link in the path of a monitored file, also to links of
directories and to links that lead to further links. Each link must also have a
single name (no hard links to it), because another account may have added a
second name. If a link is followed only because of the owner of its target, the
path in ``File`` must not continue with ``..`` after it, because the owner of the
link selects where that leads.

The owner of a link does not show who put it into a directory. An account that may
write to a directory with an existing link can move this link into a monitored
directory, unless the sticky bit is set. It still belongs to its old owner, so it
is followed. The account cannot change the text of the link, but a relative link
leads to another place after it was moved. So keep links to private files, and
relative links, in directories that no other account can change.

If a link is not followed, the file is not monitored. The error message names
the input, the link, its owner, the owner of the target, the setting that is the
reason, and the solutions. The warning in the default mode has the same content.
imfile checks a link again after two seconds before it reports it, because tools
like logrotate create a file as root and then give it to its user. Each link is
reported once, and at most ten links are reported in ten minutes. Refused links
are checked again every ten seconds, so a corrected owner needs no restart.

Links that container engines and Kubernetes create, for example from
``/var/log/containers`` to ``/var/log/pods`` and to the files of Docker, belong to
root and are followed in each mode. In rootless mode, links and files belong to the same user
and are followed, too.

What to do if a link is reported
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Typically, an application has created a link to a file that a different account
writes. Use one of these solutions:

- Configure the real path of the file in ``File`` instead of the link.
- Give the link to root with ``chown -h root <link>``. Do this only if the
  application cannot replace the link, that is, if the directory belongs to root.
  Check the owner with ``ls -l`` afterwards: some versions of uutils coreutils,
  for example 0.8.0 in Ubuntu 26.04, change the target instead if it is a
  directory. Use ``gnuchown -h`` there.
- Let the application create the link and the file with the same account.
- Set this parameter to ``on`` if you trust all accounts that may change the path.

.. warning::

   If links are followed without this check, which is the default, no untrusted
   account should be able to write to a monitored directory or to a directory that
   a link leads to. Otherwise such an account can have rsyslogd log files that
   this account may not read. We recommend to set the parameter to ``off`` if
   other accounts can write there.

The parameter can only be set for the whole module, because several inputs can
share the same directories and files.

Module usage
------------
.. _param-imfile-module-followforeignsymlinks:
.. _imfile.parameter.module.followforeignsymlinks-usage:

.. code-block:: rsyslog

   module(load="imfile" followForeignSymlinks="off")

YAML usage
----------
.. code-block:: yaml

   modules:
     - load: "imfile"
       followForeignSymlinks: "off"

See also
--------
See also :doc:`../../configuration/modules/imfile`.
