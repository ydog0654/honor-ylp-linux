# SPDX-License-Identifier: GPL-2.0-only
set -eu
umask 077
cd /run/ylp
test "$(uname -r)" = "$(cat release)"
test "$(cat /sys/module/firmware_class/parameters/path)" = /run/ylp/firmware
sha256sum --quiet -c SHA256SUMS
mkdir radio-started
record=firmware/qca/ylp-macbt.bin
test ! -e "$record"
trap 'rm -f "$record"' EXIT
install -m 0400 /var/lib/ylp-private/ylp-macbt.bin "$record"
test "$(stat -c %s "$record")" = 813
insmod macbt.ko
rm "$record"
trap - EXIT
for name in pwrseq-ylp-wcn7861 kpp ecc ecdh_generic bluetooth btqca hci_uart aead crypto_skcipher sha256 ecb ctr gcm ccm aes libarc4 mhi qrtr-mhi pci-pwrctrl-pwrseq cfg80211 mac80211 ath12k ath12k_wifi7 phy-qcom-qmp-pcie
do
    insmod "$name.ko"
done
