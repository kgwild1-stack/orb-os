# Wi-Fi update site (this fork)

Published to https://kgwild1-stack.github.io/orb-os/updates/ by .github/workflows/install-page.yml.
Gift Orbs read `manifest.json` and `manifest.sig` here each night (src/orb_update.cpp on branch
ota-v1). Only manifests signed with the key on Kevin's Mac are accepted, so nothing here can be
altered to send an Orb other software. Made by "Make Update Release.command"; do not edit by hand.
