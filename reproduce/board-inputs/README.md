# Board inputs / 板级构建输入（v0.1.2）

此目录只提供项目源码、构建步骤、校验规则及可选离线脚本。不得将原厂固件、原厂音频参数、原厂逐机校准数据或生成的私有输入提交到仓库。所有工作以普通文件进行，不涉及连接设备或写入分区。以下命令是 Linux/Nix 示例；Windows 用户可在 WSL 或 Linux 构建机使用相同工具，也可让 Agent 按步骤做等价工作。不要跳过发布版完整 SHA-256 验证。

## 1. 日用内核基础 DTB：无需 OEM 二进制输入

原先外部提供的项目已集成基础 Linux DTB `000d9220…` 可直接从本目录的完整 DT 源码构建。历史板级源码来自项目 `23c3bc0b`；依赖的 DTS/DTSI/绑定头来自 Linux `98b47e08eb63359e44082d41899a30f8ceba8660`，保留原 SPDX/版权声明。项目后期板级修改作为可审查文本 `daily-base.patch`，无需私有 DTS/DTB，也不包含 OEM 音频校准。这里使用早期已固定的源码树与发版日用 DTB 文本差异，不建议把不同内核版本 DTS 文件混装。

手工流程（或使用下方脚本）：

1. 从仓库根进入 `reproduce/board-inputs/dt-source`，检查 `sha256sum --strict -c SOURCE.sha256`。工具：Clang 21.1.8、DTC 1.8.1（含 fdtget/fdtoverlay）、GNU patch、Python 3；仓库 Nix shell 提供匹配工具。
2. 在仓库外的工作目录中用以下预处理及编译方式处理 `tree/p/nixos/phase1/lockmerge/board.dts`，校验输出 lock.dtb SHA `8018b558dea7d7c443905acd7df66212c19dbc7295475f5f8b87caba1fe3bff3`。
   ```sh
   clang -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp \
     -I "$P/nixos/phase1" -I "$K/arch/arm64/boot/dts/qcom" -I "$K/include" \
     "$SOURCE" -o "$PREPROCESSED"
   dtc -q -I dts -O dtb -o "$OUTPUT" "$PREPROCESSED"
   ```
   P、K 是此目录下的 `dt-source/tree/p`、`dt-source/tree/k`。保持原有头文件符号链接。
3. 复制 `joint.dts` 到临时工作目录，将第一行包含的 `"board.dts"` 改为 `"lockmerge/board.dts"`；同样预处理、编译为 mic.dtb。用 `fdtget -tx mic.dtb /soc@0/pinctrl@f100000 phandle` 获取 TLMM phandle，以此替换 `va.dtso` 临时副本中的两个 `<0x50 17` 开头引用（十六进制）。用 DTC 分别将 idle.dtso、buses.dtso、临时 va.dtso 编译成 dtbo；使用 `fdtoverlay -i mic.dtb -o early.dtb idle.dtbo buses.dtbo va.dtbo` 按顺序叠加。early.dtb 应为 `b3729ee2c29b866627222bdcaf2059ce342d4d6401dada8cb5b3dabc6f370fb9`，运行 `python3 check_dt.py early.dtb`。
4. `dtc -q -I dtb -O dts -o early.dts early.dtb` 反编译，预期 SHA `c49ab5f40459646749895b116b08b3689411f25aa10e2c8a0425acb4443b947a`。对这个文本应用 `daily-base.patch`（禁止 fuzz），得到 daily-base.dts，预期 SHA `be11e0e899a20ef39188a9a619342ce3bb8f2374b0f79210376d8ecd2760d99d`。DTC 编译到 compiled.dtb。
5. `python3 repack-string-table.py compiled.dtb property-order.txt rebuilt.dtb` 恢复原始 FDT 字符串表顺序及历史两处非语义填充字节，保留节点、属性值及语义不变。运行 `check_dt.py rebuilt.dtb`；再次反编译必须与 daily-base.dts 文本完全一致。最终 SHA 必须为 `000d922076124a3be4154b477db95f01588e596eedcc6d535c186121ac9f33ce`。
6. 把最终 DTB 作为既有日用构建 `tools/daily/compose.py` 的基础 DTB 输入，而非跳过发布版叠加过程。v0.1.2 的 joint-final.dtb 应匹配现有日用 manifest，包含相机、WCD、DP、音频 BE120 检查。已经实测新源码构建、校验及完整后续 compose 输出 SHA `66e3ab4a6f98f54722e300f7fa0888316b9abb74eb64e77bfee2513b5634fc60`，与发版一致。

可选一键（仓库根）：
```sh
nix-shell shell.nix --run 'reproduce/board-inputs/build-base-dtb.sh /absolute/local/NEW-base.dtb'
```
输出必须是尚不存在的普通文件，父目录已存在。脚本检查以上所有源文件/中间/最终摘要。

## 2. PCM40：项目代码与私有数据分离

`pcm40-source/` 提供完整发版基底 23 个文件中的 **18 个项目源码**，由项目保存的 `84dda88a:audit/v010/pcm40`（gain.h 则来自 `nixos/phase1/volume/gain.h`）及项目模块模板整理得到，保留原 SPDX。其余五个是本地 OEM 参数/设备校准派生文件；公开仓库 `kernel/pcm40/base.sha256` 给出原版所有文件的摘要，不是这些数据本身。注意这五个数据文件不能从另一台平板的校准件直接代用。

以下以本板原厂且匹配的 SP4 固件备份、自己的合法本地提取副本为输入。EROFS 用 erofs-utils 的 dump.erofs 对离线 ODM 分区镜像取文件；如果已有可信展开目录，则直接按同一相对路径读取。保留原镜像和提取文件的本地哈希及来源记录；绝不把整个 OEMINFO、固件或生成私有表发送公共仓库。版本不同、查找不到文件或校验不符时应停止该部件的生成，而非猜写。

### 2.1 两个已可复现的 OEM ACDB 表：spr.inc、path.inc

从 `odm_a.img` 或同版展开的 ODM 中取 `/etc/acdbdata/ylp_sia91xx/QRD_acdb_cal.acdb`，原版 ACDB SHA `17e85b5dd18596361b78ead234a995b8ce1be2548397c4c6b9be7252210843c1`。

```sh
dump.erofs --cat --path=/etc/acdbdata/ylp_sia91xx/QRD_acdb_cal.acdb "$ODM_IMAGE" > "$LOCAL_INPUT/QRD_acdb_cal.acdb"
sha256sum "$LOCAL_INPUT/QRD_acdb_cal.acdb"
```

手工生成（所有二进制、生成 C 私有表必须只在本地）：
- ACDB 文件从第 12 字节后逐块读取 4 字节表名、LE u32 长度及对应 payload；按 CDLU → CDDE/CDDO → POOL 索引关联。CDLU 每组为 LE u32 键宽及计数；记录含键、定义和偏移索引、末尾字段。CDDE 定义记录是 (IID, PID)，CDDO 对应 POOL 偏移；POOL 起始 u32 是内容长度。仅接受以下三条无键参数，删除重复相同 payload，但拒绝歧义、越界及长度不符。
- SPR IID `0x4165`：PID `0x800113a` 内容 4 B，对应 spr_map；PID `0x800115b` 内容 44 B，对应 spr_avsync。分别用 LE 四个 u32 (IID,PID,内容长度,0) 封装内容，再填零至 8 B 对齐，得到 24、64 字节两包。转为 LE u32 的小写十六进制 C 静态数组（逗号+空格分隔，LF 换行），先 map 再 avsync，形成 spr.inc。
- IID `0x40ca` / PID `0x800101f` 内容 40 B 的固定 2×2 音频矩阵，前 8 B 按 LE IHH 解析必须为 (2,2,2)。同样封装为 56 B 包，摘要 `606c953fb595ea38d143c92ff6677ebd7531a8d4a7212e14b941aa2c49d78d70`。附加在项目源码模板 `pcm40-source/path.inc.in` 末尾作为 `static const u32 mix28[] = {…};`，即 path.inc。
- 按 `base.sha256` 对两个生成文件严格匹配。可选 Python 脚本：
  ```sh
  python3 reproduce/board-inputs/derive-acdb.py "$LOCAL_INPUT/QRD_acdb_cal.acdb" "$LOCAL_ACDB_OUTPUT"
  ```
  输出目录须为仓库外且不存在。已使用合法本地已存同版 ACDB 验证两个输出 byte-for-byte 匹配原版。无需发布其内容。

### 2.2 graph.inc、banks.inc、nominal.h 的来源和现有阻塞

- graph.inc 来源于同一 OEM ACDB 的无键标称扬声器拓扑分支 `0xf5000001`，并结合 ODM 的 usecaseKvManager.xml、mixer_paths、resourcemanager 和历史 Audio11 已核验的四条 TDM/Lane 端点消息（source.tdm/source.lane/sink.tdm/sink.lane）。原项目 Audio15 的 pack.py 将 29 个模块、31 条边、5 个子图及原有 4 个保护模型和 2 个静态模型封装成 C 数据。**这四条端点消息的独立原厂取证转换尚未完整公开；只靠 ACDB 与 XML 不能保证重建 exact graph.inc。** 不得直接复制另一台设备的私有拓扑或用猜测替代保护模型。
- banks.inc 由原项目 Audio16 的 inputs.py 组装：Audio13 经实际原厂路径匹配验证的 PA 配方和 IV 参数、Audio15 的 graph.inc、ODM 中 `/etc/audio/sia91xx/sixth_wrapper_cfg.xml` 的 VDD 表、`/etc/audio/ylp_sia91xx/calib_range.coef` 与 `calib_range_285.coef`，以及本机原厂 OEMINFO 逐机校准记录。原厂 PA 配方/IV 来自原版 `odm/firmware/sipa.bin`、`vendor/lib64/libdev_smartpa.so`、`vendor/lib64/libpal_cust.so`、`vendor_dlkm/lib/modules/snd-audio-cust.ko`、ACDB 和同机原厂事件轨迹的互证；**当前私有配方与轨迹还不能仅靠已公开源码独立还原，不能伪造。** OEMINFO 原项目定位为本机原厂备份中的 OEM_INFO 记录（offset 0x28000；核对原版记录签名/版本/类型/长度，再从下一个 512 B 数据块中偏移 0x24 读六个 LE u32）；前四值必须独立非零、后两零，通过对应 ODM 两份校准范围校验。此记录布局只在已知 SP4 同板原厂输入确认，必须另行记录自己设备的合法输入摘要和版本，不可跨版本猜用偏移。最终 banks.inc 含 6 组 PA 配方、公共 IV、VDD 十档表及本机自己的四项 R0。
- nominal.h 从经过验证的 graph.inc 的 g0、g1、g2 读取，每个包跳过 4 个封装头 u32，余下 1154 个 LE u32 的 4616 B 模型；按原模型消息格式取得双方 selector 0/1、cmd 0x2f、length 60 的唯一记录（原项目 Audio24 adapt.py）。记录的 offset 12 为 LE float，转毫单位 `int(value*1000+0.5)`；六值必须为正，前四与 banks.inc 中的本机 R0 差值严格小于 1000。C 数组 `static const u32 nominal24[] = {…};` 六个十进制数以逗号（无空格）连接，以 LF 结尾。

这里的说明供离线取证定位，并非三个文件已能独立公开重建的承诺。尤其 OEM 参数版本与逐机数据可能不同。既有 v0.1.2 原版 23 文件及后续 result manifest 是历史同输入构建的严格证据，不能改写这些摘要以让任意文件通过。目标设备真实校准不同需要单独的逐机来源清单（镜像/文件源版本、私有输入与生成 SHA、目标输出 SHA、保护模型/PA/温度/电压和 R0 合法性验证记录），保持所有驱动保护约束与型号验证；须有独立逐机验证路线后才能作为该机版本交付。不要把维护者设备校准或替代默认值当作第二台板的合法输入。

### 2.3 完整验证与现有构建入口

- 检查已提供的 18 个项目源：`python3 reproduce/board-inputs/assemble-pcm40.py --check-public`。
- 本地已合法得到并核验全部五个私有派生文件的情况下，将它们放在仓库外私有目录。手工把 18 个基底源码与这五个文件复制进新的本地源码目录（不要复制 path.inc.in 模板），再逐条运行 `sha256sum -c "$REPO/kernel/pcm40/base.sha256"`。或者运行 `python3 reproduce/board-inputs/assemble-pcm40.py "$LOCAL_FIVE" "$NEW_PCM40_SOURCE"`，脚本在输出前验证 23 个摘要，输出仅到仓库外、不存在的目录。
- 通过后才使用仓库 PCM40 原有补丁构建及 `result.sha256` 检查。已经测试使用维护者合法同板独立备份三项私有文件与重新生成两项文件组成的全部 23 项摘要通过；**第二台不同单元的 independently extracted R0 路线仍待证实及适配，不能说明任意设备已经从零完整复刻扬声器保护功能。**
