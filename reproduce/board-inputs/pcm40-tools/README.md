# PCM40 local input generators / PCM40 本机输入生成器

These GPL-2.0-only project scripts reconstruct the five local PCM40 include
files from the matching stock SP4 files and **the target unit's own** intact
factory backup and recorded playback evidence. They run offline on regular
files. They do not connect to the tablet, modify a partition, or distribute
firmware, generated OEM tables, calibration, trim values, or device logs.

The public release hashes are for the original development unit. A successful
private generation on another unit is not itself hardware acceptance or an
exact release reproduction.

## 1. 准备输入

需要 Python 3.10+、erofs-utils（`dump.erofs`）、LLVM 21.1.8
（`llvm-objcopy`）、Python Unicorn（已核验 2.1.4）。
可使用现有构建环境加 Unicorn 依赖。仅生成拓扑时不需要 Unicorn/LLVM。

在仓库外建立仅本人可访问的目录，例如 `mkdir -m 700 "$HOME/ylp-audio-local"`。
所有读入、生成文件和运行日志都留在这里，不加入 Git。

- 来自同一台目标机合法、只读保存的 SP4 原厂 `odm_a.img`、
  `vendor_a.img`、`vendor_dlkm_a.img`（或对应槽的同版逻辑分区）。
  从 super 取得逻辑分区的现有流程见 [原厂输入说明](../../stock/README.md)。
- 同版 `modem_a.img`，用于提取 ADSP 的 `/image/adsp.b38`。
- 本机原厂 `oeminfo.img` 及采集时保存的 SHA-256 清单。
- 本机原厂 `bootfail_info.img` 中已有的完整、匹配此版本的
  low_latency_out 六路播放事件区间（含开关、读回、修调 CRC、类型和会话结束）。
  需要采集时保存的 SHA-256 清单。日志不一定包含完整区间；
  空日志、截断日志或不同版本日志不能生成可信 PA 输入。
  不要求开启新的设备权限，不提供刷写、修改校准或获取未授权数据的操作。

## 2. 从本地镜像提取固定的 13 项 XML/ACDB/库/模块及 ADSP 表

从公开仓库根目录运行。以下路径均为示例，替换为自己的合法备份路径。
`WORK` 必须是已存在的私有目录，`WORK/input` 必须不存在。

```sh
T="$PWD/reproduce/board-inputs/pcm40-tools"
WORK="$HOME/ylp-audio-local"
BACKUP=/absolute/path/to/own-backup

python3 -B "$T/extract-stock.py" \
  --odm "$BACKUP/logical/slot-a/odm_a.img" \
  --vendor "$BACKUP/logical/slot-a/vendor_a.img" \
  --vendor-dlkm "$BACKUP/logical/slot-a/vendor_dlkm_a.img" \
  --modem "$BACKUP/images/modem_a.img" \
  --output "$WORK/input"
```

脚本会检查每个提取文件的版本摘要（[INPUTS.sha256](INPUTS.sha256)），
不匹配即停止。若已有合法同版展开文件，也可直接按清单相对路径
放入 `$WORK/input/stock/`；ADSP 表放入 `$WORK/input/adsp.b38`。
不可混用不同版本或从他机取得校准。不要将输出公开。

## 3. 生成

**只生成不含逐机 R0 的拓扑文件**（仍含厂商派生数据，仍不可分发）：

```sh
python3 -B "$T/generate.py" --inputs "$WORK/input" \
  --output "$WORK/graph-only" --graph-only
```

得到 `graph.inc`、`path.inc`、`spr.inc`。
Audio11 端点现在直接从固定 ACDB 的 TMLU/MTKT/MTLU/CDLU
提取，按原先验证过的 LE 布局封装，不再要求外部私有端点文件；
Audio15 打包其子图、连接和原厂保护模型。

**生成全部五个文件**：

先从本人备份保存的摘要清单取得两个哈希（以下使用原备份格式举例）：

```sh
TRACE_SHA=$(awk '$2=="images/bootfail_info.img"{print $1}' "$BACKUP/SHA256SUMS")
OEMINFO_SHA=$(awk '$2=="images/oeminfo.img"{print $1}' "$BACKUP/SHA256SUMS")
python3 -B "$T/find-trace.py" "$BACKUP/images/bootfail_info.img"
```

最后一条只打印候选 byte ranges，不打印日志或寄存器值。
若存在唯一完整候选，下一条自动选取；存在多个时，在命令末尾加
`--trace-range START END`，使用经本人核对的候选；没有完整区间就停止，
不要伪造日志、复用另一台设备的事件或放宽模型校验。

```sh
python3 -B "$T/generate.py" --inputs "$WORK/input" \
  --trace "$BACKUP/images/bootfail_info.img" --trace-sha256 "$TRACE_SHA" \
  --oeminfo "$BACKUP/images/oeminfo.img" --oeminfo-sha256 "$OEMINFO_SHA" \
  --output "$WORK/five"
```

流程：
1. Audio11/15 提取及组装 graph；现有 derive-acdb 生成 SPR/路径表。
2. Audio9/10 在 Unicorn 内回放固定的原厂 ARM64 指令，校验同机原厂事件
   的六路身份、顺序、读回、修调 CRC 及 IV 消息；不访问实体寄存器。
3. Audio13 从匹配的 SIPA 配方和上述回放生成临时本地材料。
4. Audio16 组装六路 PA 配方、IV、VDD/温度保护和本机 OEMINFO 四项 R0。
   不使用默认或供其他平板的 R0；校验实际备份摘要、记录布局及范围。
5. Audio24 从原厂图取得六项标称模型，检查与本机 R0 的匹配范围。
   仅输出五个私有派生文件及本地 `LOCAL-RECEIPT.json`。
   临时中间文件不进入仓库。

## 4. 验证及接入构建

脚本对公共版本固定的四个非逐机文件逐项严格核验。
`banks.inc` 如因合法本机 R0 等逐机差异而不匹配历史 SHA，
本地回执会标明差异，**不得使用旧发布摘要冒充厂商/逐机校准验证，也不得直接装机**。
若五项都与历史摘要一致且来源确认为本机，可以用既有 23 项组装：

```sh
python3 -B reproduce/board-inputs/assemble-pcm40.py \
  "$WORK/five" "$WORK/pcm40"
```

然后按 [日用构建入口](../../../docs/local-build.md) 使用该私有 PCM40 源目录。
新的逐机校准构建及实际扬声器保护条件须单独验证；目前公开日用
manifest 仍然严格锁定历史发布版，不自动接受不同单元的输出。

**实测状态：** 使用原开发机原厂 SP4 备份，公开入口重新提取 13 项原厂文件，
自动定位单个 166 事件区间，回放六路，并从原机 OEMINFO 生成全部五项；
五项与历史 base SHA-256 完全一致，23 项 assemble 检查通过。
额外验证 graph-only 三项成功；没有对另一台平板进行验证，没有连接设备、
写入分区或试音。不能声称所有设备均可直接完成硬件验收。

## English quick guide

From your own legally obtained, matching SP4 backup, run `extract-stock.py`
with the ODM, vendor, vendor_dlkm and modem EROFS images (or provide the
verified file layout described above). Use `generate.py --graph-only` for
three non-unit-specific includes. For all five, provide **your own tablet's**
OEMINFO and complete original Android playback trace, plus their recorded
backup hashes. `find-trace.py` locates candidate byte ranges without printing
the private records; `generate.py` validates the chosen full interval and
replays the vendor instruction fragments in host memory. No real device IO
takes place. Only exact matching release inputs pass the existing historical
`assemble-pcm40.py`; other units require separately validated per-unit
build inputs and speaker protection acceptance. Do not share OEM data,
calibration, intermediate data, or generated includes. Missing evidence is
a real blocker, not a reason to guess values.

## Source provenance / 源码来源

The project-authored GPL-2.0-only source is restored from the original
Audio1 (ACDB parser), Audio3 (graph selection), Audio7 (model parser),
Audio9 (offline ARM64 replay), Audio10 (stock event validation and IV),
Audio11 (endpoint extraction), Audio13 (PA scene assembly),
Audio15 (graph assembly), Audio16 (local materializer), and Audio24
(nominal model extraction). The historical code is adapted to explicit
local inputs, variable trace offsets, a common private work directory
and guarded command-line entry points; original format and version checks
remain, with final historical checks unchanged. No third-party binary,
captured data, raw per-device values, original private repository history,
or execution logs are included.
