# SPDX-License-Identifier: GPL-2.0-only
# Session control only. Keep the current sink, routes and volume in place.
set -euo pipefail
node=alsa_output.ylp_w00.six
mode=${1:-status}
if (( $# > 1 )); then
    exit 2
fi
case "$mode" in
    standard) value=true ;;
    off) value=false ;;
    status) ;;
    *) echo 'Usage: ylp-speaker-effect [standard|off|status]' >&2; exit 2 ;;
esac

read_mode() {
    pw-dump -N "$node" | jq -er --arg name "$node" '
        [ .[] | select(.type == "PipeWire:Interface:Node" and
                       .info.props["node.name"] == $name and
                       .info.props["media.class"] == "Audio/Sink")
          | .info ] |
        if length != 1 then error("expected one YLP speaker sink") else .[0] end |
        [ .params.Props[]?.params? | arrays
          | index("ylp:Standard") as $i | select($i != null) | .[$i+1] ] as $control |
        if $control == [true] then "standard" elif $control == [false] then "off"
        elif $control == [] and .state == "suspended" and
             (.props["audioconvert.filter-graph.1"] // "" | contains("ylp_tone"))
        then "suspended"
        else error("YLP speaker control unavailable or ambiguous") end'
}

current=$(read_mode)
if [[ $mode != status && $current != "$mode" ]]; then
    pw-cli set-param "$node" Props "{ params = [ \"ylp:Standard\" $value ] }" >/dev/null
    current=$(read_mode)
    # PipeWire 1.6 stores controls on the graph before instantiating its
    # plugins. It only publishes their Props once a format is negotiated.
    if [[ $current == suspended ]]; then
        echo "$mode requested, check status during playback" >&2
        exit 0
    fi
    if [[ $current != "$mode" ]]; then
        echo "YLP speaker mode did not change" >&2
        exit 1
    fi
fi
echo "$current"
