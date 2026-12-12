# FNS-Updater Trusted CA Certificate Bundle

- File: `resources/certs/cacert.pem` (embedded in ROMFS at `romfs:/certs/cacert.pem`)
- Origin: Mozilla NSS root certificate store (`certdata.txt`), distributed via MSYS2/devkitPro `ca-certificates` (`usr/ssl/certs/ca-bundle.crt`)
- License: Mozilla Public License 2.0 (MPL-2.0) — https://www.mozilla.org/en-US/MPL/2.0/
- Certificates included: 152 trusted root CAs
- Size: 232574 bytes
- SHA-256: `11ee82febf9057ba28b6d4dc3ba14020492bd612a245c70c2a9cd6e2408829a6`

## Usage Policy in FNS-Updater

1. All CFW package selection API calls (`CostelaCNX/CNX`, `rashevskyv/kefir`), optional `HEAD` checks, and `.zip` downloads MUST use:
   - `CURLOPT_SSL_VERIFYPEER = 1L`
   - `CURLOPT_SSL_VERIFYHOST = 2L`
   - `CURLOPT_CAINFO = "romfs:/certs/cacert.pem"`
   - HTTPS-only protocols (`CURLPROTO_HTTPS`) with strict step-by-step redirect allowlist verification for GitHub and GitHub release asset CDNs.
2. If `romfs:/certs/cacert.pem` is missing, unreadable, or fails TLS verification on the Switch, the operation MUST abort immediately with an explicit error and MUST NEVER fall back to `CURLOPT_SSL_VERIFYPEER = 0L`.
3. Note: Runtime TLS verification of this bundle on real Nintendo Switch hardware (`switch-curl` + `switch-mbedtls` + ROMFS) must be validated on-console before enabling direct migration apply.
