# Application development

Read the [design](../../docs/superpowers/specs/2026-12-22-wake-mac-design.md), then the owning
component and its README before editing. Keep `main` as the device composition root and
`app_wake` portable between device and PC. Keep logic in plain C modules with tests in `tests/`.

The board acts as a keyboard, so limit what it can do: the firmware sends only the wake key,
and no function takes other keys or text. The board never unlocks the Mac. It accepts a new
pairing only after a button press on the board.

The app uses no Wi-Fi and no accounts, and it stores no images or face data. Never write
Bluetooth addresses to the log. Applications must work with the public Tools components alone:
never import private Vibe Mode sources or read its private namespaces. Do not erase NVS to
recover from an error.

Store files on the board NAND only through the BSP's `mosaico_nand_storage`
component: enable `CONFIG_MOSAICO_NAND_STORAGE_ENABLE`, mount `/nand` with
`mosaico_nand_storage_mount()` and resolve the component from the same BSP
checkout or revision as `esp-mosaico-bsp`. Its manifest selects the patched SPI
NAND, Dhara and LittleFS components; any other LittleFS use in the application
must take `joltwallet/littlefs` from that BSP revision. Vibe Mode shares this
volume. Do not mount `bsp_nand_flash_init_blockdev()` or registry
`spi_nand_flash`/`littlefs` yourself: LittleFS rejects a block count that
differs from its superblock, while the FTL capacity varies with Vibe Mode's
bad-block reserve and the bad-block estimate, so such mounts fail on valid
volumes. Call `mosaico_nand_storage_reclaim()` after committed changes once all
files are closed.

Never format NAND automatically, including through `format_if_mount_failed`.
When mounting fails, keep the UI and Recovery available. An application that
cannot run without NAND calls `iris_ota_support_enter_recovery()`; Vibe Mode then
explains the fault and formats only after the user confirms.

Declare CMake dependencies explicitly and run focused behavior checks. Device
operations use the consuming workspace's `mosaico.py`; preserve credentials,
identity and user data.
