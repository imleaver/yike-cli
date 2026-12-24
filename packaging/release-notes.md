A command line client for 一刻相册 (photo.baidu.com). Unofficial, not affiliated with Baidu.

**macOS or Linux**

```sh
curl -fsSL https://github.com/imleaver/yike-cli/releases/latest/download/install.sh | sh
```

**Windows** (PowerShell)

```powershell
irm https://github.com/imleaver/yike-cli/releases/latest/download/install.ps1 | iex
```

Then run `yike login`.

| File | For |
| --- | --- |
| `yike-macos-universal.tar.gz` | macOS 13 or later, Apple silicon and Intel |
| `yike-linux-x86_64.tar.gz` | Linux on Intel/AMD, any distribution with CA certificates installed |
| `yike-linux-arm64.tar.gz` | Linux on 64-bit ARM, such as a Raspberry Pi with a 64-bit system |
| `yike-windows-x86_64.zip` | Windows 10 (1903) or later |

The binaries are not code-signed. If you download a file in a browser instead of using the installer, macOS or Windows
may warn about it. `SHA256SUMS` lists the checksums, which the installers verify.
