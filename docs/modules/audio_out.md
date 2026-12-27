# Audio Out

Audio Out is built into the Engine and has Inlets `left` (Left) and `right` (Right, copies Left when uncabled), no Outlets, and one Parameter: `gain` (Master, -60 to +6 dB, default 0, Decibels, -12 at the middle). Its label is Master in the UI.

Master is applied to each Audio Out's summed stereo input before the single Safety Limiter and before multiple Audio Outs are summed. The gain is `10^(dB/20)` except that the minimum -60 dB is exact silence (gain 0). A change of Master uses the Engine's 5 ms Parameter ramp, including Control Slots and host events, so it has no zipper step; the canonical tests check static level, exact silence at the minimum with the limiter on and off, the 240-sample ramp at 48 kHz, and that +6 dB on a near-full-scale signal is limited rather than exceeding the ceiling.

The Safety Limiter remains a Patch Setting (`settings.safety_limiter`, on by default) and is not a Parameter. The Engine measures the final stereo peak and RMS for the read-only window meter and the live MCP `read_meters` tool; those measurements are published through lock-free atomics.
