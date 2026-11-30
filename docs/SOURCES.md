# Corresponding source of a release

A Pylon `.ipk` from this repository (Native-Webos/vplayer) is built from the parts below. Together they
are the package's complete corresponding source (GPL-3.0 §6). The package names this page in
`licenses/SOURCE.txt`.

| Part | Where | Pinned by |
|---|---|---|
| Pylon itself, build scripts, our VLC patches | this repository at the release tag, e.g. [`v0.1.0`](https://github.com/Native-Webos/vplayer/tree/v0.1.0) (GitHub's "Source code" archive of the release) | the tag |
| webos-native-app-kit | <https://github.com/Native-Webos/webos-native-app-kit> | commit `KIT_REF` in the `Makefile` (`1c6a7436eec8f82c9dd2b6e03acdb8ac60c71261` at the time of writing) |
| VLC 3.0.24 | <https://code.videolan.org/videolan/vlc>, also on <https://github.com/videolan/vlc> | tag `3.0.24`, commit `6de05adcbaf2e8b85fe86aad4169393098628119`; `libvlc/patches/vlc/` applied on top |
| VLC's contribs (FFmpeg, libass, dav1d, …) | VideoLAN's contrib mirror <https://downloads.videolan.org/pub/contrib/>, else each project's own site, as VLC's build fetches them | `contrib/src/*/SHA512SUMS` in VLC's source (postproc: the git commit in its `.githash`) |

## Getting all of it

```sh
git clone https://github.com/Native-Webos/vplayer && cd vplayer
git checkout vX.Y.Z
make full-sources    # third_party/: the kit at KIT_REF, VLC with our patches, every contrib tarball
make ipk             # builds the same package (Docker; the contribs take about an hour the first time)
```

`make full-sources` downloads and builds nothing else: it needs git, Docker and the network. The
contrib tarballs come from VideoLAN's mirror or the project's own site, as VLC's build fetches them,
and every file is checked against VLC's SHA512SUMS.

If one of the places above goes away:

- the kit: any copy that keeps the pinned commit, e.g. a GitHub fork:
  `make full-sources KIT_REPO=<another copy>`;
- VLC: `make full-sources VLC_REPO=https://github.com/videolan/vlc.git`;
- the contribs: `CONTRIB_MIRROR=<URL>` names a release or folder that has `tarballs.txt` and the
  files it lists, tried before VLC's own sites (`ls third_party/vlc-3.0.24/contrib/tarballs` after
  `make full-sources` gives both).

`make source-tarball TAG=vX.Y.Z` packs the repository at the tag and `third_party/` into one archive
(about 400 MB), for an offline copy.
