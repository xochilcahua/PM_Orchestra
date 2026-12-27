# Random

Generates random values between -1 and 1 scaled by Amount, paced by its own Rate or by Clock pulses when cabled. Stepped holds each value, Smooth glides between values, Walk drifts in small steps, and Pattern repeats a loop of Length values that mutate with probability Change (Reset jumps back to step 1 in Pattern mode only).

Cable Clock's Pulse into Random's Clock with Pattern mode, Length 8, and Change 0.25, then send Out through Range into Quantizer for a slowly evolving melody.
