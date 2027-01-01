---
name: changelog
description: Write the player-facing release changelog for a new NullDC4Wii alpha version (e.g. "changelog for a0.810", "release notes since the last version"). Use whenever the user asks for a changelog, release notes or a version announcement for this project.
---

# NullDC4Wii release changelog

Audience: players reading the GitHub release / Discord, not developers. Write in
English, whatever language the request is in.

## 1. Find the commit range

Releases are marked by "version change : alpha X" commits (spelling varies, search
case-insensitively for `version|versio` and `alpha|a0.`).

- Range = previous version-change commit (excluded) .. new version-change commit
  or HEAD.
- Do not trust the `alphaX` git tag as the start: `alpha0.809` points one commit
  *before* its version-change commit, so `alpha0.809..HEAD` wrongly re-lists
  what 0.809 already shipped.

```sh
git log -i -E --grep='versi?on? ?n?change' --format='%h %ad %s' --date=short -5
git log <prev>..HEAD --stat
git diff <prev>..HEAD -- apps/discs/game_presets.cfg apps/discs/user_controls.cfg README.md wii/main.cpp
```

## 2. Gather the content

- Read the diffs, not only the commit titles.
- **Game presets**: list every game section of `game_presets.cfg` that was added or
  changed, by game name. Mention `[default]` changes only if a player would notice.
- **New menu options / cfg keys**: give the on-screen name and where it is.
- **Contributors**: merged pull requests and non-maintainer authors in the range
  get "submitted by @login" and a thanks line. Omit both if there are none.
- Only claim what the repo supports. "Confirmed", FPS gains or compatibility need
  a commit message or cfg comment saying so; "untested on Wii" stays untested.
  Leave out fixes to features that never shipped in a release.

## 3. Check the version strings

Report any that still show the old version (do not edit them unasked):

- `apps/apps/nulldc4wii/meta.xml`: `<name>`, `<version>`, `<release_date>`
- `wii/main.cpp`: options footer, file browser title, `NDC_UPDATE_VERSION` (the
  update checker compares it with the release tag)
- `wii/wii_ingame_menu.cpp`: "GAME MENU (alpha X)"

## 4. Write it

Hand it over in the chat inside a four-backtick `markdown` block so the raw text
can be copied. Use this template; replace the `<...>` parts, keep the fixed text
as it is, and drop an optional section rather than leave it empty.

```markdown
<Headline: the 2-4 biggest items, one line>

<Optional: one or two sentences on what is confirmed or still needs work>

## ⚙️ Improvements

### <Topic>

<short player-facing bullets>

## 📝 Presets updated

### Game Presets

- <Game>: <what the preset fixes>

<If any preset changed: remind players to update game_presets.cfg on the SD card>

Doesn't necessary mean these games are 100% compatible or what. Check Compatibility wiki

Remember that this emulator goal is primary about multiplayer games

## 👨‍💻 Developers

<Optional: under-the-hood changes, a few bullets>

## 🧰 Please update compatibility Guide

Please tell me any finding of better presets on discord or update compatibility wiki : 

https://wiibrew.org/wiki/NullDC4Wii/Compatibility

## ❌ Please report BUGS and Regression !!!

Please report any bugs & regression ! (=thing that used to work before that now doesn't work)

You can do that :  
- Github : open an issue
- Discord : https://discord.gg/sJst6jmQyH
- Email : xalegamingchannel@gmail.com


## 🎮 Optional Extras

Wii & WiiU Fowarders : See attachements

**You don't need to redownload the fowarder if you already have it**

Wii Forwarder by @Ploggy
Wii U Overclock Forwarder (integrated) by @Zeox-Gamer
```
