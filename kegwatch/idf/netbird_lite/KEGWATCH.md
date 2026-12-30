# netbird_lite (vendored)

netbird-lite v0.3.0 from https://github.com/insight-it-gmbh/netbird-esp32
(`components/netbird_lite` at tag `v0.3.0`), Apache-2.0, see LICENSE/NOTICE.

One local change, in CMakeLists.txt: the private define
`randombytes=nbl_tweetnacl_randombytes`. tweetnacl calls a `randombytes()`
that netbird-lite provides (esp_fill_random), and ESPHome's libsodium also
defines `randombytes()`, so the link fails with a duplicate symbol. The define
renames netbird-lite's definition and tweetnacl's call inside this component
only. libsodium's version is not used instead: its default backend reads
/dev/urandom and aborts where that is missing.

To update: copy the new `components/netbird_lite` over this folder, re-apply
the define, keep this file.
