# Publish G3 screen MCU firmware to the existing OTA server

The only public delivery endpoint is the existing OTA service at \`https://phicomm.fjrcn.com\`.

- Latest manifest: \`https://phicomm.fjrcn.com/g3/screen-mcu/latest.json\`
- Current image: the immutable URL in the manifest's \`url\` field
- No GitHub Release is created for new builds.
- No GitHub Pages mirror, domestic \`phicomm.fjrcn.cn\` cache, or stable/beta/dev channel is used.
- The Worker returns \`Cache-Control: no-store\` for both the manifest and the MCU binary.

## Automatic publishing flow

1. A change is pushed to \`fix/**\`, \`hotfix/**\`, or \`release/screen-*\`.
2. \`Screen host and preview contracts\` runs on that exact commit.
3. Only a successful push CI run triggers the pinned SWM34S build.
4. The release workflow verifies the target, install gate, application layout, exact 421,888-byte size, source commit, and SHA-256.
5. It uploads the binary to the existing \`phicomm-ota\` R2 bucket at \`g3/screen-mcu/<commit>/screen_firmware.bin\`, reads it back through the OTA hostname, and only then updates the single \`g3/screen-mcu/latest.json\` pointer.
6. It verifies the public manifest and binary again. Older CI runs cannot roll the pointer back.

The Actions artifact is retained for 30 days as an internal build record only; it is not a download mirror.

## One-time credential

The publishing job uses the GitHub Actions environment \`signed-ota-production\` and the environment secret \`CLOUDFLARE_API_TOKEN\`. The token needs R2 object read/write permission for the existing \`phicomm-ota\` bucket. If this environment/secret is not already available to this repository, add it once under the screen-MCU repository's Settings → Environments → \`signed-ota-production\`. No other hostname, cache, or distribution credential is needed.

The OTA Worker route is deployed from \`iotcloud-community-firmware\`; the MCU workflow only uploads objects to the existing bucket.
