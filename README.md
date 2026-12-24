# yike

A C++ command line client for 一刻相册 (photo.baidu.com), built to be driven by a person or by an AI agent.

It uses the same private web API as the site. Baidu does not document it, so a site update can break commands.
This is an unofficial project, not affiliated with or endorsed by Baidu.

## Install

macOS or Linux, into `~/.local/bin`:

```sh
curl -fsSL https://github.com/imleaver/yike-cli/releases/latest/download/install.sh | sh
```

Windows, in PowerShell:

```powershell
irm https://github.com/imleaver/yike-cli/releases/latest/download/install.ps1 | iex
```

Or pick a file from the [releases page](https://github.com/imleaver/yike-cli/releases/latest). There are builds for
macOS 13+ (Apple silicon and Intel), Linux (x86_64 and arm64, any distribution) and Windows 10 1903+ (x86_64).
They are not code-signed, so macOS or Windows may warn about a file downloaded in a browser.

### Build from source

Needs a C++20 compiler and libcurl 7.85 or later. On macOS both come with Xcode's tools.

```sh
make test
make install
```

`make install` puts `yike` in `~/.local/bin`; use `PREFIX=/somewhere` for another place. `packaging/` has the scripts
behind the release builds.

## Log in

`yike login` opens a QR code. Scan it with the 一刻相册 or 百度 app and confirm. It expires after about 3 minutes.

If Baidu asks for extra verification, `yike login --cookie-stdin` accepts the `Cookie` request header of a signed-in
photo.baidu.com tab on stdin.

The session is stored in `~/.config/yike/session.cookies`, readable only by you (on Windows, under
your user folder with its normal permissions). **It gives access to your Baidu
account, so treat it like a password.** `yike logout` deletes the local copy.

## Commands

Run `yike --help` for the full list.

```bash
yike list --limit 20 --type image
yike list --from 2026-12-01 --to 2026-12-07 --limit 0
yike list --limit 10 --thumbs /tmp/previews
yike places
yike search --tag 食物 --limit 10
yike download FSID -o ~/Downloads
yike upload a.jpg b.mp4 --album "Trip"
```

## Contract for scripts and agents

- JSON on stdout when piped, a tab-separated table on a terminal. `--json` and `--text` force one.
- Errors are one JSON object on stderr: `{"error": ..., "exit": ..., "errno": ...}`.
- Exit codes: 0 ok, 1 failed, 2 bad usage, 3 login needed, 4 some items failed.
- Files are identified by `fsid`, a string of digits. Albums take an id or an exact title.
- `delete`, `album remove` and `album delete` change nothing without `--yes`.
- `delete` moves files to the recycle bin. There is deliberately no command to purge it.
- Downloads never overwrite a different file; the fsid is added to the name instead.

## Notes

- `--from` stops early because `list` is sorted by date taken. An old `--to` still has to page through everything newer.
- `--from` and `--to` use this computer's time zone; `taken` is the camera's own clock when the photo records it.
- iPhone Live Photos (`.livp`) download as a `.zip` holding the still image and the video.
- Uploads take their dates from EXIF or, without it, the file's modification time.
- `third_party/nlohmann/json.hpp` is nlohmann/json 3.12.0 (MIT).

## License

MIT, see [LICENSE](LICENSE). The bundled nlohmann/json has its own MIT license in `third_party/nlohmann/LICENSE.MIT`.
