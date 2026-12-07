#pragma once

/*
    game_presets.h - Per-game preset system for NullDC4Wii
    game_presets.cfg lives next to boot.dol (sd:/apps/nulldc4wii/ or
    usb:/apps/nulldc4wii/) or in the games folder - loadGamePresets() in
    wii/main.cpp probes both devices and hands the winner to
    game_presets_load().
*/

#ifdef __cplusplus
extern "C" {
#endif

/**
 * boot_message="..." in game_presets.cfg: free text shown to the player right
 * after the options menu, just before the controls/launch screen. A continues,
 * B returns to the options menu. Empty when the matched section (or [default])
 * did not set one. Not sticky across game selections.
 */
#define BOOT_MESSAGE_MAX 192
extern char g_boot_message[BOOT_MESSAGE_MAX];

/**
 * Remember the preset config file path and log how many sections it holds.
 * Nothing is parsed or stored in RAM — game_presets_apply() streams the
 * file back off the card/drive each launch.
 * Safe to call even if the file doesn't exist (prints a warning, uses defaults).
 * @param cfg_path Full path e.g. "sd:/discs/game_presets.cfg" or
 *                 "usb:/apps/nulldc4wii/game_presets.cfg"
 */
void game_presets_load(const char* cfg_path);

/**
 * Stream the config file and apply [default] plus the first matching
 * preset for the given file path.
 * Must be called AFTER game_presets_load() and BEFORE displayOptionsMenu()
 * so the options screen already shows the preset values.
 * Sets g_matched_preset_name to the matched keyword, or "" if no match.
 * @param filepath Full path to the selected disc/elf image
 */
void game_presets_apply(const char* filepath);

/**
 * Same as game_presets_apply(), but the per-game section is picked by `preset`
 * (the launcher's "-preset <name>") instead of by the disc filename: the name
 * is matched against the [alias] groups exactly as a filename would be.
 * NULL, "" or "auto" mean "no override" and behave like game_presets_apply().
 * A name that matches no section falls back to the filename match.
 * @param filepath Full path to the selected disc/elf image
 * @param preset   Preset name, e.g. "powerstone"
 */
void game_presets_apply_named(const char* filepath, const char* preset);

/**
 * Apply a standalone key=value file written by the in-game CONFIG page
 * (SAVE CONFIG). Unlike game_presets_apply(), no section header is needed and
 * every recognised key in the file is applied in order; unknown keys print the
 * usual warning. s_cfg_path and g_matched_preset_name are left untouched, so
 * this is safe to call mid-game: it only writes the live preset globals.
 * Only frame-live presets are written by SAVE CONFIG, so nothing here needs a
 * relaunch to take effect.
 * @param cfg_path Full path to the custom config file
 */
void game_presets_apply_custom(const char* cfg_path);

/**
 * Name of the last matched preset keyword (empty string if no match).
 * Displayed in the options menu under the game name.
 */
extern char g_matched_preset_name[];

/**
 * True when the matched section used <angle> brackets in the .cfg, i.e. a
 * Wii-U-only section. Display the name as <name> instead of [name].
 */
extern bool g_matched_preset_is_wiiu;

#ifdef __cplusplus
}
#endif
