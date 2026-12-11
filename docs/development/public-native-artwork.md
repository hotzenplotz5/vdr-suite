# Public native artwork assets

The Core owns the original Web film and music genre SVGs. The standalone
`make install-public-artwork` target installs these unchanged into
`/usr/share/vdr-suite-artwork/vdr-suite-brand` (directories 0755, files 0644).
It is included in install-runtime and the daemon Debian payload; the MLD
adapter stages the same target. No daemon build is needed for an assets-only
installation. PREFIX, DESTDIR and PUBLIC_ARTWORK_DIR follow the install
variables. Existing Web and channel-logo locations remain compatible;
there is one source collection, with installed compatibility copies.
No symlinks are placed in the sealed runtime stage (its contract rejects
them). Private state, cache and existing directory permissions are untouched.
The native client reads this public location before legacy default roots.

Regression: `make test-install-public-artwork` checks original bytes, modes
under umask 077 and unchanged private directories. Real yaVDR evidence:
both legacy parent directories were root:root 0700, all sample reads as vdr
failed EACCES, while the actual 57 individual SVGs decoded successfully
as root. Real native rendering after installation remains to be verified.
