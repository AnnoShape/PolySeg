# Add-ons: AnnoCeller and AnnoVault (commercial)

PolySeg is complete on its own. Two separate, paid products build around a PolySeg project folder.
They are not part of this repository, and PolySeg has no code that depends on them.

| | AnnoCeller | AnnoVault |
|---|---|---|
| What it is | Desktop sync client for project folders | Team server for annotation data |
| Status | In development; core sync redesign in progress | Phase 2, in development |
| Needs a server | No | It is the server |

**AnnoCeller** keeps a byte-exact, encrypted copy of a PolySeg project folder on Amazon S3, an
S3-compatible store (MinIO, Ceph) or a local disk/NAS. It adds snapshots and restore, named label
sets (for example `ground_truth` and a second annotation pass for repeatability checks), two-way
sync with conflict detection, an upload-only mode, short per-image work leases to reduce collisions
between people, and an IoU/Dice quality report between label sets. Encryption is always on
(client-side, plus server-side where the storage offers it).

**AnnoVault** is an on-premises team server that AnnoCeller can use as one more storage target. It
adds users and roles and central serving of data; validation workflows and audit come later.

AnnoCeller and AnnoVault are not covered by the MIT license of PolySeg.

**Getting the add-ons.** Contact the author through the GitLab project
[gitlab.com/lustachowicz/PolySeg](https://gitlab.com/lustachowicz/PolySeg): open a
[new issue](https://gitlab.com/lustachowicz/PolySeg/-/issues/new) and tick **This issue is
confidential**, so only you and the maintainers can read it. Linux (Ubuntu) is the supported
platform for both add-ons.
