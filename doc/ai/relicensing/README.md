<!-- SPDX-License-Identifier: Apache-2.0 -->
# Relicensing provenance ledger

This directory records, file by file, why a file may move to Apache-2.0
during the staged relicensing of rsyslog, or why it cannot yet.

## Layout

One YAML file per source file, in `ledger/`. The name is the repository path
with `/` replaced by `__`, for example `runtime__modules.c.yaml`. One file per
entry means that independent relicensing pull requests never touch the same
file.

## Contents of an entry

- `file`, `spdx` (identifier the file carries now), `former_spdx` (after a
  change), `status` (`open`, `partially_cleared`, `relicensed`: the file
  carries Apache-2.0 now).
- `history_reviewed_at`: the commit the history review ran against.
- `method`: how the history was examined. It names the blame review, the
  sysklogd comparison and the upstream-library comparison.
- `upstream_comparison`: list, one item per library the file uses (see below).
  Use `none_applicable` with a one-sentence reason for files without any
  library relation, for example plain scripts.
- `contributors`: every non-Adiscon contributor found, with commits, number of
  surviving lines and a `basis`.

## Bases

- `adiscon_owned`: author is on the confirmed Adiscon identity list.
- `consent`: written consent to Apache-2.0 exists. The record itself is kept
  privately; an entry names only the date.
- `replaced`: the lines were reimplemented; the commit is named.
- `removed`: the code was deleted; the commit is named.
- `no_surviving_lines`: the contribution no longer exists at the reviewed
  commit.
- `non_protectable`: purely mechanical or trivial lines (blank lines, braces,
  renames, names dictated by an external interface). Every use needs a stated
  reason.
- `third_party_keep`: third-party code under its own compatible license; the
  file is not relicensed.
- `third_party_origin`: lines committed by Adiscon but copied from a foreign
  source (found by the upstream comparison). Counts as `open` until the lines
  are `replaced` or `removed`.
- `open`: not yet resolved.

A file is `cleared` only when every contributor has a basis other than
`open`. Do not change a file's SPDX identifier before that.

## Mandatory history review steps

Every file needs both steps before it can be `cleared`:

1. Contributor review: `git blame -w -M -C -C`, `git log --follow`, and a scan of
   commit texts for credits. Compare very old files with the sysklogd 1.4.1
   import (`8c0a18588`).
2. Upstream-library comparison: blame shows who committed code, not who wrote
   it. Code that looks like library examples is checked against the upstream
   sources of every library the file uses, even when all its lines are
   Adiscon commits. Typical hits are callbacks, error handling, comments copied
   from manual pages, and compatibility blocks. Compare against the library
   releases that were current when the code was added and against current
   releases, covering source, `apps/`, `demos/`, `test/` and the manual pages.

   Record the result in `upstream_comparison`:

   ```yaml
   upstream_comparison:
     - library: OpenSSL
       releases: [OpenSSL_1_0_2o, OpenSSL_1_1_1w, openssl-3.0.13]
       sources: [crypto/bio/bio_cb.c, apps/s_cb.c]
       result: match_found        # none | match_found
       disposition: replaced      # replaced | removed | third_party_keep | non_protectable
       commits: [0da05ec68]
       note: >-
         What matched, how much, and the limits of the evidence.
   ```

   Name in `method` that the comparison was done and list the libraries and exact release tags compared. If a match
   is found, replace the code or remove it, and state in `note` what matched and
   the limits of the evidence (for example, that the exact upstream version
   used at the time is unknown).

A finding made after a pull request exists is squashed into the same
single-commit pull request. For a file already merged, it goes into one new
single-commit pull request that also updates the ledger entry.

Only public facts belong here. Written consents and legal correspondence are
kept in a private place and are referred to by date.
