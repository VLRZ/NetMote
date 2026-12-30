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

## LAN setup

Install NetMote on each Windows computer that should be remotely controlled. Enable **Direct Network** on each host and set a host passcode. The panel discovers NetMote hosts on connected Ethernet and Wi-Fi subnets. Use **Settings** to add additional IPv4 subnets as CIDR entries, one per line.

No VPN or NetBird account is required for this LAN edition. Keep host passcodes private and use the application PIN to protect access to the local control window.

## License

This project is distributed under the GNU Affero General Public License v3.0. See [LICENSE](LICENSE) and [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
