# Asset policy

Bird Game 3 aims to be fully open, forkable, and redistributable. Every asset must have clear rights for redistribution and modification.

## Required metadata

Each third-party or contributed asset must record:
- Asset name and local path.
- Creator / source.
- Source URL or contribution reference.
- Exact license and version.
- Required attribution text.
- Whether modification and redistribution are allowed.
- Date acquired or contributed.

## Accepted asset sources

An asset may be used only after its individual license has been checked. A platform's general terms do not automatically apply to every item hosted there.

Do not assume that assets labeled "free", "downloadable", or "royalty-free" may be redistributed inside an open-source repository.

## Preferred policy

- Project-created code: MIT.
- Project documentation: CC BY 4.0.
- Project-created models, textures, animations, and audio: CC BY 4.0 by default, with attribution to the creator.
- Third-party assets: retain their original license and notices; use only when compatible with the project's distribution model.

## Asset manifest

Every asset pack should include an `ASSET_LICENSES.md` manifest in its directory. If provenance or license is unclear, the asset must not be merged.

## Large files

Do not commit large source art files or raw scans until repository storage strategy is agreed. Git LFS may be evaluated for large assets, with its storage and bandwidth limits documented for contributors.
