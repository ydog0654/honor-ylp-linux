# Reproduce the public build

[Overview](../README.md) · [Source revisions](sources.md) · [Hardware scope](hardware.md)

Use an x86-64 Linux host with Git and Nix. No tablet or proprietary
firmware is needed. The [shell](../shell.nix) pins Nixpkgs and LLVM 21.
Run from the repository root. Keep the same shell for the kernel commands.

For U-Boot, start with the [separate U-Boot guide](../u-boot/README.md).
It uses its own source repository, shell, compiler and output directory.

## 1. Prepare a clean source tree

```sh
nix-shell --pure
work=$(mktemp -d)
git clone --depth 1 --branch v7.4-rc6 --no-checkout \
  https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git "$work/upstream"
tools/prepare.sh "$work/upstream" "$work/linux"
```

An existing Linux Git repository with [the required commit](../kernel/upstream)
works in place of `"$work/upstream"`. The script archives that commit
without changing the input checkout. It applies the [series](../kernel/series)
in file order, copies [the board sources](../board/) and checks all 445
listed files. Look for `Verified Linux sources`. A missing commit, patch
error or hash mismatch stops preparation. Use a fresh destination outside
any Git checkout for each replay.

To repeat the digest check on the prepared sources, stay in the same shell.

```sh
manifest=$PWD/kernel/files.sha256
(cd "$work/linux" && sha256sum --strict --quiet -c "$manifest")
```

## 2. Run the short checks

```sh
tools/test.sh
tools/build.sh "$work/linux" "$work/obj" check
```

[The tests](../tools/test.sh) use local sockets, fake clocks and temporary
files. They cover Pogo events and the [NixOS helpers](integration.md).
They do not load drivers or communicate with a tablet.

[The build script](../tools/build.sh) verifies the digests again and
replaces the **output** `.config` with the [preview configuration](../kernel/preview.config).
Use a dedicated output directory. It checks the selected options, compiles
40 objects and builds the base DTB. [The DT check](../tools/check-dtb.sh)
resolves the supply phandles and PMIC temperature channel in the base tree
and a temporary dual-radio composition. The temporary variant is discarded.
The check uses Kbuild's usual warning settings for inherited node addresses.
It covers the listed connections only. It does not run a full schema audit.

## 3. Link the kernel and modules

```sh
tools/build.sh "$work/linux" "$work/obj" full
cat "$work/obj/include/config/kernel.release"
wc -l "$work/obj/modules.order"
```

`full` includes `check`. The normal release string is
`7.4.0-rc6-ylp-preview`. Look under `"$work/obj"` for these outputs.

| File | Meaning |
| --- | --- |
| `arch/arm64/boot/Image` | ARM64 kernel with an empty embedded firmware list |
| `arch/arm64/boot/dts/qcom/kaanapali-honor-ylp-w00.dtb` | Base board, including the M31 and UFS REFGEN connections |
| `modules.order` | Build order for 34 in-tree modules |
| `relay/ylp-oem.ko` and `relay/crc-itu-t.ko` | External Pogo relay and CRC modules |

The preview leaves sleep tracing, stage display, debugfs and dynamic
debug off. To compile with sleep tracing, use a separate object directory.

```sh
YLP_TRACE=1 tools/build.sh "$work/linux" "$work/trace" check
```

The same variable works with `full`. Tracing allocates per-CPU buffers
and can affect timing. Preserve the original output directory if comparing
the two configurations.

## 4. Evaluate the NixOS example

Leave the kernel shell and run this from the repository root.

```sh
nix-instantiate nixos -A rootfs
```

This evaluates an AArch64 stage 2 system and prints a derivation path.
With a configured AArch64 builder or emulation, the optional build is

```sh
nix-build nixos -A rootfs --no-out-link
```

The [example](../nixos/configuration.nix) expects an external kernel,
stage 1 and an ext4 root labelled `YLP-ROOTFS`. The root account is locked.
It supplies no credentials, desktop, remote access or automatic hardware
services. The example does not turn the kernel outputs into a boot image.
