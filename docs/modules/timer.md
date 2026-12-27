# Timer

Measures time in exact sample frames between pulses: with Stop uncabled, Time holds the seconds between the last two Starts; with Stop cabled, it holds the seconds from Start to the next Stop. Rate outputs 1 divided by Time, and Elapsed counts seconds since the last Start up to 1000 s.

Cable Clock's Pulse into Start and send Time to a Delay's Time knob (set Delay's Time knob to 0 first) so echoes automatically follow the clock speed.
