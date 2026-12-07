Spurenleser 0.10.3 / lilygo_t_sim7000g_20200415 / tracker_ota_v1
Source commit: ab3533328c0e44e8850dbeaf913a854b46ccb552

Public USB images only. No device credentials or OTA signature are included.
manifest.json updates an existing matching layout (app + OTA selection).
manifest-install.json installs the bootloader and partition table as well.
Do not merge images across gaps or erase flash: NVS and telemetry occupy those gaps.
Use the browser installer: https://matviienkop.github.io/spurenleser/install/
A clean board still needs private backend provisioning and Android setup.
Verify this bundle with: sha256sum -c SHA256SUMS
