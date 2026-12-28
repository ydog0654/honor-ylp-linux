// SPDX-License-Identifier: GPL-2.0-only
/* Fixed board transaction, no user PCM, register, calibration or volume input. */
#include <linux/completion.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/pinctrl/consumer.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/spmi.h>
#include <linux/unaligned.h>
#include <dt-bindings/soc/qcom,gpr.h>
#include <dt-bindings/sound/qcom,q6dsp-lpass-ports.h>
#include "audioreach.h"
#include "q6prm.h"

struct word { u16 reg, val; };
struct operation { u16 reg, op, mask, val, us; };
struct recipe {
	u8 type, code, ninit, nstart, ntrim;
	struct word init[28];
	struct operation start[10], stop[3];
	struct word mask[8];
};
struct temp_row { int threshold; u32 coeff[6]; };
struct supply_row { u32 threshold, value[6], effective_input[6]; };
#include "banks.inc"
#include "graph.inc"

struct item16 { const u32 *data; int len; };
#define ITEM(x) { x, sizeof(x) }
static const struct item16 cfg[] = {
	STATIC_EP15, PROTECTION15, ITEM(source_agm), ITEM(source_tdm),
	ITEM(sink_agm), ITEM(sink_tdm),
};
static const u32 groups[] = {0x1800ea03,0x1800ea0a,0x1800ea0b};
static const u8 address[] = {0x6b,0x6c,0x6d,0x6c,0x6b,0x6d};
static const u8 boost_pin[] = {11,12,0,10,9,0};
#define FE16 0x40bd
#define AP16 0x424a
#define SAMPLES16 384
#define PERIOD16 (4 * SAMPLES16)
#define PERIODS16 8
#define BYTES16 (1920 * PERIODS16)
#define ALLOC16 ALIGN(BYTES16,4096)
#define TRY(x) do { int _rc = (x); if (_rc) return _rc; } while (0)
#define PHASE(x) do { state.step = #x; TRY(x); } while (0)

struct session16 {
	bool pins_checked, pins_ready;
	struct completion complete;
	spinlock_t lock;
	struct platform_device *dais, *prm, *pins;
	struct pinctrl *ctrl;
	struct pinctrl_state *active, *idle;
	struct gpio_desc *rst[2], *claim33[6];
	struct spmi_device *pm[2];
	struct i2c_adapter *adapter[2];
	struct i2c_client *client[6];
	struct power_supply *battery;
	gpr_port_t *port;
	const char *step;
	u32 level_iid, level;
	bool reading_spr;
	u64 session_us, absolute_us, stream_ts;
	u32 time_flags;
	u32 polls[6];
	u16 edge32[6][2], raw32[6][PERIODS16];
	u8 n32[6];
	u16 irq29[6], enabled29[6], status29[6];
	u32 handle, token, expect, command, destination, response, sid;
	u8 get[320];
	u32 get_len, report_len[6];
	u32 query_pid, query_len, query_select;
	int status, period, ctl, cleanup;
	bool staging, accepted, waiting, lost, ready, graph, va, clock, prepared, started;
	u8 verified31, live, touched, closed, raised, resets, r0, iv, limits, vdd_ok, changed;
	u32 vdd_index, end_iid, end_status;
	ktime_t last_write;
	int temp_avg, temp_applied, uv_avg, uv_applied;
	u8 hoc_ok;
	u8 report[6][296];
	u64 phys;
	void *pcm;
	dma_addr_t dma;
};
static struct session16 state;
#include "get.h"
static void polling28(void);
#include "wire.h"
#include "path.inc"
#include "mfc.h"
#include "nominal.h"
#include "cold.h"
#include "hardware.h"
#include "sequence.h"
#ifdef VIRTUAL16
#include "virt.h"
#endif
#include "pcm.h"
MODULE_LICENSE("GPL");
