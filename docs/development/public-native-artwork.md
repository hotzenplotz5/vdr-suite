# Public native artwork assets

Core owns the original Web film and music genre SVGs. The standalone
`make install-public-artwork` target installs these unchanged into the
existing package data path `/usr/share/vdr-suite/channel-logos/vdr-suite-brand`.
It explicitly sets the three package-owned public directory modes to 0755
and SVGs to 0644. The normal runtime and Debian payload already own this
tree; the MLD adapter stages the same target. No daemon build is needed for
an assets-only installation. The existing cache payload remains compatible.
No new sibling artwork directory or symlink is required. Existing cache,
state, configuration, secrets and host ancestor modes are unchanged.

Real yaVDR evidence: both legacy parents were root:root 0700, eight reads
as vdr failed EACCES, while all 57 individual SVGs decoded as root. The
temporary public sibling path and compatibility symlink yielded 7/7 film
and 7/7 music artwork on the first stable frame, with unchanged VDR PID
334264. The final canonical path repair must be verified separately.

Regression: make test-install-public-artwork checks original bytes, repairs
the three public modes under umask 077 and preserves private modes.
Full staged deployment repairs the same three public directories only.
