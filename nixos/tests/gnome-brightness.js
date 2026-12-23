// SPDX-License-Identifier: GPL-2.0-only
// Appended to the Shell monitor identity and state methods by the Nix test.
const realGLib = imports.gi.GLib;
const GLib = {
    Variant: realGLib.Variant,
    PRIORITY_DEFAULT: realGLib.PRIORITY_DEFAULT,
    timeout_add_once(_priority, delay, callback) {
        if (delay !== 300)
            throw new Error('unexpected save interval');
        callback();
        return 0;
    },
};
let saved;
const global = {
    set_persistent_state(name, variant) {
        if (name !== 'brightnesses')
            throw new Error('unexpected state name');
        saved = variant.get_data_as_bytes();
    },
    get_persistent_state(type, name) {
        if (type !== 'a(sssssd)' || name !== 'brightnesses')
            throw new Error('unexpected state schema');
        return saved && realGLib.Variant.new_from_bytes(
            realGLib.VariantType.new(type), saved, false);
    },
};

function monitor(vendor, product, serial, mode = 'default') {
    return {
        get_monitors: () => [{
            get_vendor: () => vendor,
            get_product: () => product,
            get_serial: () => serial,
            get_color_mode_string: () => mode,
            get_connector: () => 'DSI-1',
        }],
    };
}

function state(fields, value) {
    const s = new State();
    s._monitorScales = new Map([[0, {monitor: monitor(...fields), value}]]);
    return s;
}

const noEdid = [null, null, null];
const savedLevel = (1026 - 40) / (4095 - 40);
if (ARGV[0] === 'upstream') {
    let rejected = false;
    try {
        state(noEdid, savedLevel)._saveBrightnesses();
    } catch (e) {
        if (!String(e).includes('Argument string may not be null'))
            throw e;
        rejected = true;
        print('Reproduced', e.message);
    }
    if (!rejected || saved)
        throw new Error('missing negative control');
} else {
    const ids = [noEdid, [null, 'b', 'c'], ['a', null, 'c'],
        ['a', 'b', null], ['a', 'b', 'c']];
    for (const fields of ids) {
        saved = null;
        state(fields, 0.9)._saveBrightnesses();
        state(fields, savedLevel)._saveBrightnesses();
        const reader = state(fields, 0);
        reader._loadBrightnesses();
        const level = reader._monitorScales.get(0).value;
        const rows = reader._getState();
        if (Math.round(40 + 4055 * level) !== 1026 || rows.length !== 1)
            throw new Error('restore or deduplication failed');
        const expected = [...fields.map(v => v ?? 'unknown'), 'default', 'DSI-1'];
        if (JSON.stringify(rows[0].id.toTuple()) !== JSON.stringify(expected))
            throw new Error('unexpected monitor identity');
        const other = state([...fields, 'bt2100'], 0.1);
        other._loadBrightnesses();
        if (other._monitorScales.get(0).value !== -1)
            throw new Error('cross-mode lookup');
    }
    print('PASS null, partial and complete EDID fields, replacement, reload, mode isolation');
}
