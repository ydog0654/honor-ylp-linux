#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
export LANG=C.UTF-8 LC_ALL=C.UTF-8
root=$(cd "$(dirname "$0")/.." && pwd)
test "$#" = 3 || { echo "usage: $0 SOURCE OUTPUT check|full" >&2; exit 2; }
src=$(realpath "$1")
out=$(realpath -m "$2")
case "$3" in check|full) ;; *) exit 2 ;; esac
(cd "$src" && sha256sum --strict --quiet -c "$root/kernel/files.sha256")
mkdir -p "$out"
export KBUILD_BUILD_USER=ylp KBUILD_BUILD_HOST=preview KBUILD_BUILD_VERSION=1
export KBUILD_BUILD_TIMESTAMP='2026-12-15 00:00:00 UTC'
export LD_LIBRARY_PATH=$(pkg-config --variable=libdir libcrypto)
args=(-C "$src" O="$out" ARCH=arm64 LLVM=1 CC="$TARGET_CLANG" HOSTCC=cc LOCALVERSION= -j"$(nproc)")
cp "$root/kernel/preview.config" "$out/.config"
case "${YLP_TRACE:-0}" in
  0) trace=n ;;
  1) trace=y; "$src/scripts/config" --file "$out/.config" -e YLP_SLEEP_TRACE ;;
  *) echo "YLP_TRACE must be 0 or 1" >&2; exit 2 ;;
esac
make "${args[@]}" olddefconfig
test "$("$src/scripts/config" --file "$out/.config" -s YLP_SLEEP_TRACE)" = "$trace"
for required in ENERGY_MODEL NO_HZ_IDLE CPU_IDLE_GOV_TEO QCOM_ICC_BWMON \
    PCIEASPM_POWER_SUPERSAVE DRM_MSM_YLP_DAILYUSE ZONE_DMA32 QCOM_SPMI_ADC5_GEN3 \
    QCOM_SPMI_TEMP_ALARM YLP_UFS_S2IDLE_H8 QCOM_RPMHPD PHY_QCOM_M31_EUSB \
    PHY_QCOM_QMP_UFS VIDEO_QCOM_IRIS SND_SOC_QDSP6_APM; do
    grep -qx "CONFIG_$required=y" "$out/.config" || {
        echo "Expected CONFIG_$required=y" >&2
        exit 1
    }
done
grep -qx 'CONFIG_EXTRA_FIRMWARE=""' "$out/.config"
if grep -Eq '^CONFIG_(DEBUG_FS|DYNAMIC_DEBUG|YLP_STAGE_DISPLAY|DRM_MSM_GPU_STATE)=y' "$out/.config"; then exit 1; fi
dtb=qcom/kaanapali-honor-ylp-w00.dtb
objects=(
    drivers/cpufreq/scmi-cpufreq.o
    drivers/cpuidle/ylp-sleep.o
    drivers/cpuidle/cpuidle-psci.o
    kernel/power/suspend.o
    drivers/irqchip/irq-gic-v3.o
    drivers/spmi/spmi-pmic-arb.o
    drivers/input/misc/pm8941-pwrkey.o
    drivers/firmware/arm_scmi/driver.o
    drivers/soc/qcom/icc-bwmon.o
    drivers/soc/qcom/rpmh-rsc.o
    drivers/misc/fastrpc.o
    drivers/pmdomain/qcom/rpmhpd.o
    drivers/iio/adc/qcom-spmi-adc5-gen3.o
    drivers/thermal/qcom/qcom-spmi-temp-alarm.o
    drivers/power/supply/qcom_battmgr_ro.o
    drivers/soc/qcom/pmic_glink.o
    drivers/rpmsg/qcom_glink_native.o

    drivers/ufs/core/ufshcd.o
    drivers/ufs/host/ufs-qcom.o
    drivers/phy/qualcomm/phy-qcom-qmp-ufs.o
    drivers/phy/qualcomm/phy-qcom-m31-eusb2.o
    drivers/usb/dwc3/gadget.o
    drivers/clk/qcom/gcc-kaanapali.o
    drivers/pci/controller/dwc/pcie-qcom.o
    drivers/bus/mhi/host/pm.o
    drivers/net/wireless/ath/ath12k/pci.o
    drivers/bluetooth/hci_qca.o

    drivers/soundwire/qcom.o
    drivers/pinctrl/qcom/pinctrl-lpass-lpi.o
    drivers/pinctrl/qcom/pinctrl-sm8650-lpass-lpi.o
    sound/soc/qcom/qdsp6/q6apm.o
    sound/soc/qcom/qdsp6/q6apm-dai.o
    drivers/gpu/drm/msm/disp/dpu1/dpu_encoder.o
    drivers/gpu/drm/msm/ylp_first.o
    drivers/gpu/drm/msm/adreno/a6xx_gmu.o
    drivers/gpu/drm/panel/panel-ylp-w00.o
    drivers/media/platform/qcom/iris/iris_core.o
    drivers/media/platform/qcom/iris/iris_hfi_gen2_response.o
    drivers/input/touchscreen/ylp-t174/spi.o
    drivers/input/keyboard/ylp-pogo-relay/serial.o
    drivers/input/keyboard/ylp-pogo-relay/relay.o
)
make "${args[@]}" "$dtb" "${objects[@]}"
"$root/tools/check-dtb.sh" "$src" "$out/arch/arm64/boot/dts/$dtb"
if [[ $3 == full ]]; then
    make "${args[@]}" Image modules
    relay="$out/relay"
    mkdir -p "$relay"
    cp "$src"/drivers/input/keyboard/ylp-pogo-relay/{relay.c,serial.c,rx.h} "$src/lib/crc/crc-itu-t.c" "$relay/"
    printf '%s\n' 'obj-m := crc-itu-t.o ylp-oem.o' 'ylp-oem-y := serial.o relay.o' > "$relay/Makefile"
    make "${args[@]}" M="$relay" modules
fi
