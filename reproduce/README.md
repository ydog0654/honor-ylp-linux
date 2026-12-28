# Independent reproduction / 从零独立复刻

[中文 Agent 指南](../docs/reproduce-from-zero.zh-CN.md) · [English Agent guide](../docs/reproduce-from-zero.md)

This directory contains **source and optional reference builders**, not
an automated installer. Use the manual input and output descriptions first:
an agent may implement the same verified transformations with its own tools.
No actual Android firmware, flashable images, device records or user secrets
are committed. All generated outputs are private local files.

本目录提供可复现的源码和可选参考实现，而不是要求用户执行一个大安装脚本。
Agent 应先理解每一步、按目标环境选择合适工具，再核对输出格式和摘要；
不强制使用维护者的文件路径、发行版或构建机。实际产物、原厂输入、个人数据均在本地。

## Host environment / 主机环境

- **Windows:** obtain the compatible stock package/backup and preserve
  hashes locally (PowerShell `Get-FileHash -Algorithm SHA256`, or another
  normal checksum tool). 7-Zip can inspect supported containers and
  ordinary files. For EROFS/dynamic partition image extraction, kernel,
  U-Boot, ext4, and NixOS builds use WSL2 with a Linux distribution, a
  Linux VM, or a trusted Linux build host. Prefer the Linux filesystem
  inside WSL for build trees, not a Windows-mounted directory with
  different permissions/link semantics. Windows itself is not the
  validated Nix or ARM64 kernel build environment.
- **macOS:** use normal archive tooling and `shasum -a 256` for accessible local backups. For Linux/NixOS, U-Boot, device-tree and ext4 work use an ARM64 Linux VM on Apple Silicon, a suitably configured builder, or a remote Linux host; Intel Macs require ARM64 build capability. Supported Android platform-tools can connect to the device.
- **Linux:** the release pins its Nixpkgs/toolchains and source. Distro
  packages or other compatible implementations may perform the extraction
  and readback checks if they produce the same results; use the pinned
  environment for exact reproducibility. x86-64 needs an ARM64 build route
  for NixOS (native ARM64 or trusted remote/emulated builder).
- **Already-running tablet:** the [native build](../docs/tablet-build.md)
  can reuse existing checked sources and the build cache. Keep current
  working root and a known-good kernel volume.

Windows 和 macOS 用户可以自主解包和校验；EROFS、DTB、Linux、U-Boot、NixOS 和 ext4
通常转至 WSL2/Linux 虚拟机或 Linux 构建机处理。x86-64 构建主机还需合适的
ARM64 构建能力。不得把 Windows 未验证环境的失败误判为原厂文件错，也不要求
对方安装完整 NixOS 工作站。先核对工具可用性。

## Workflow / 工作顺序

| Step | Manual/reference entry | Expected local result |
| --- | --- | --- |
| 1 | [Target inventory](../docs/reproduce-from-zero.zh-CN.md) | Owner's real board, original backups, target-specific GPT and software choices |
| 2 | [Stock preparation](stock/README.md) | Five built-in firmware files; 67 early stock-derived files; W00 NVM generation from stock's actual RF table; owner-only registry and OEM-signed radio record. Regdb/topologies separately built/provisioned. |
| 3 | [Board inputs](board-inputs/README.md) | Rebuilt historical exact Linux base DTB; PCM40 source reconstruction and local per-unit protection input inventory |
| 4 | [Loader](loader/README.zh-CN.md) | Exact control DTB, target-local pairing and source-built BM01 payload; independent rescue prerequisites |
| 5 | [NixOS stage2](../nixos/reproducible/README.md) | Custom ARM64 NixOS closure, login/desktop/software configuration, private root image and actual root pairing |
| 6 | [Daily Linux](../docs/local-build.md), [stage1](../stage1/README.md) | Same-build Image/notes/module list, integrated DTB, initramfs/cmdline with device-local identity and roots |
| 7 | [Offline volume](../tools/volume.py) | Four files in matched 64 MiB ext4 ordinary file; per-file and complete checksums |
| 8 | [Acceptance and diagnosis](../docs/reproduce-from-zero.zh-CN.md) | Component-by-component evidence and honest blockers; real device installation remains the owner's separate decision |

Any input with a hash mismatch must be traced to the release/source
revision, file format, board or individual calibration; never substitute
identities/coefficients, relax a hardware safety check, or alter boot trust
to make the build succeed. The offline route covers increasingly many
components, but independently authorized final boot carrier, historical B2,
per-unit protection input compatibility and full hardware service deployment
must still meet their respective documented acceptance conditions.
