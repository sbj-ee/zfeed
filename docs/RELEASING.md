# Releasing zfeed

1. Set the same version in the CMake `project()` call and `VERSION`, update the header of `README.md`, and date the top entry in `CHANGELOG.md`.
2. Merge the change after CI passes.
3. Push a tag `v<version>` on the merged commit.

The Release workflow builds and tests the Linux amd64 `.deb`. After a required reviewer approves the GitHub `release` environment, it signs `SHA256SUMS` with zfeed's minisign key and the trusted comment `zfeed <tag> SHA256SUMS`. It publishes the `.deb`, `SHA256SUMS`, and `SHA256SUMS.minisig`. It fails if the version, the package, or either secret is missing.

The `release` environment allows only `v*` tags and holds:

- `MINISIGN_SECRET_KEY`: the contents of zfeed's password-protected minisign secret key file.
- `MINISIGN_PASSWORD`: the password for that key.

The matching public key is `packaging/minisign.pub` (key ID `A244C766FFCC3446`). CMake embeds it in the application. A build without a public key refuses to install updates.

macOS releases are planned for v0.5 and are not part of the current workflow.
