# Image Gallery – package metadata

The functional Image Gallery add-on lives in [`addons/image-gallery/`](../../addons/image-gallery/README.md), including its source code, tests, artwork, roadmap and changelog.

This directory retains only the inert module metadata (`addon.json`, this README and `AGENTS.md`). The stable module ID is `image`; the optional runtime package is `vdr-suite-addon-image`. Metadata alone does not activate it.

`make stage-addon MODULE=image` and `make build-addon-deb MODULE=image` remain metadata-only. The functional optional package uses `make stage-image-gallery-runtime` with an explicitly isolated `DESTDIR`. Installation does not enable the gallery. Enable it under Settings → Add-ons → Image Gallery and configure picture sources there. The initial Ubuntu source remains `/srv/picture`. See the [add-on documentation](../../addons/image-gallery/README.md) for configuration, API and testing.
