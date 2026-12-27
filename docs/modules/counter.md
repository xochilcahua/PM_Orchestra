# Counter

Counts pulses up at Up and down at Down from 0 to Length minus 1, sending the count times Step to Count. At the ends it either wraps around or stops, pulsing Wrap on each wrap or attempt to pass the end; Reset jumps back to 0.

Patch Clock's Pulse into Up with Length 4 and Step 1, then cable Count into Select's Select (offset by 1 with Math) or Range to step through a four-note phrase.
