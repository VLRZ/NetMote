# NetMote for Windows

NetMote is a Windows remote desktop host for direct connections over a local Ethernet or Wi-Fi network. This repository contains the Windows app and the shared components required to build it.

## Build

Requirements: Windows 10 or 11, Visual Studio C++ Build Tools, CMake 3.24 or newer, and PowerShell.

```powershell
./windows/build.ps1 -Architecture x64
```

To create a complete installer with its application payload embedded:

```powershell
./windows/release.ps1 -Architecture x64 -Cache "$env:LOCALAPPDATA/NetMoteBuild" -OutputDir ./dist
```

The installer is written to `dist/NetMote-<version>-windows-x64-setup.exe`.

## GitHub releases and updates

The app checks the public GitHub Release manifest at `https://github.com/VLRZ/NetMote/releases/latest/download/latest.json`. A custom domain is not needed. Silent update checks download and install a newer version automatically; a manual **Check for Updates** still asks before installing. The tray checks in the background every 24 hours and waits for active incoming remote sessions to end before installing. Unattended installation into Program Files uses the Windows service (**Remote unlock**); without the service, Windows may require an administrator approval prompt. To publish an update, push a stable version tag such as `v0.5`. The Windows Release workflow builds the installer and portable archive, adds their SHA-256 hashes to `latest.json`, and publishes all three files as release assets. A two-part tag such as `v0.5` is packaged with the Windows file version `0.5.0`.

## LAN setup

Install NetMote on each Windows computer that should be remotely controlled. Enable **Direct Network** on each host and set a host passcode. The panel discovers NetMote hosts on connected Ethernet and Wi-Fi subnets. Use **Settings** to add additional IPv4 subnets as CIDR entries, one per line.

No VPN or NetBird account is required for this LAN edition. Keep host passcodes private and use the application PIN to protect access to the local control window.

## License

This project is distributed under the GNU Affero General Public License v3.0. See [LICENSE](LICENSE) and [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
