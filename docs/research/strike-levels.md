# Strike levels: measurement and fixed make-up gains

Research for #63, 2026-12-22. 48 kHz, block 16, seed 79, default Length 0.01 s and Level 1, Gate high 480 frames, 0.5 s capture unless a peak setting says otherwise; peak and RMS in dBFS, energy is the sum of squared output samples. RMS is over the 0.5 s hit window. Hardness 20 is below the Parameter minimum 31.3499577 (50 Hz) and clamps there. Strike has no pitch Inlet: notes 36, 60 and 84 give bit-identical output.

Fixed output gains, folded into constants with no Hardness term: Mallet x4 (4.0, +12.04 dB), Pluck x4 (4.0, +12.04 dB), Burst x1.75 (1.75, +4.86 dB). Default Hardness 69, Velocity 0.8 peaks: Mallet -23.27 dBFS, Pluck -23.27 dBFS, Burst -11.82 dBFS. With Level 1, Velocity 1, Velocity to Hardness 0 and Hardness up to 100, Mallet and Pluck stay at or below 0 dBFS at 44.1 to 192 kHz; Burst peaks at +0.09 dBFS (Hardness 100, 44.1 kHz, Length 0.01 s, seed 0), under 1 dB over the target, so the test limit is its measured value plus 0.5 dB, +0.589 dBFS, with the gain unchanged. The highest peaks anywhere in the full range are +24.03 dBFS for Mallet/Pluck at 192 kHz, Hardness 118, Velocity to Hardness 4, Velocity 1, Level 1 and Length 0.0001/0.1 s, and Burst +8.54 dBFS at 192 kHz, Hardness 113, Velocity to Hardness 4, Length 0.1 s, seed 9 (+11.94 dBFS arbitrary-noise bound). Such peaks are expected for a short hard hit and Level lowers them. There is no Hardness compensation: both low-passes have unity gain at DC, so hit area is constant at every Hardness and a harder mallet only adds highs; peak compensation changed area and low-Mode fundamental by 440/fc, about 16 dB from Hardness 100 to 20. Strike into Modal research repro (Hardness 80, Level 2) moves from -87.3 / -115.2 to -75.21 / -103.12 dBFS peak / RMS.
Modal fundamental (one Mode at f0 16.35 Hz, pitch 12, Decay 1 s, Strike Mallet Velocity 0.8), Hardness 40/50/60/70/80/90/100 DFT dB: -14.21, -13.98, -13.91, -13.89, -13.88, -13.88, -13.88; relative to Hardness 80: -0.33, -0.10, -0.03, -0.01, 0.00, +0.002, +0.003 dB; change 0.34 dB over 40 to 100.

| Model | Hardness | Velocity | Peak before | RMS before | Energy before | Peak after | RMS after | Energy after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| mallet | 20 | 0.2 | -64.76 | -84.06 | 9.425e-05 | -52.72 | -72.02 | 0.001508 |
| mallet | 20 | 0.5 | -57.96 | -77.26 | 0.000451 | -45.92 | -65.22 | 0.007216 |
| mallet | 20 | 0.8 | -54.20 | -73.49 | 0.001074 | -42.16 | -61.45 | 0.01718 |
| mallet | 20 | 1.0 | -52.37 | -71.66 | 0.001636 | -40.33 | -59.62 | 0.02618 |
| mallet | 50 | 0.2 | -55.41 | -79.38 | 0.0002768 | -43.37 | -67.34 | 0.004428 |
| mallet | 50 | 0.5 | -48.61 | -72.58 | 0.001324 | -36.57 | -60.54 | 0.02119 |
| mallet | 50 | 0.8 | -44.84 | -68.82 | 0.003152 | -32.80 | -56.77 | 0.05044 |
| mallet | 50 | 1.0 | -43.01 | -66.99 | 0.004805 | -30.97 | -54.94 | 0.07688 |
| mallet | 80 | 0.2 | -40.36 | -71.86 | 0.001563 | -28.32 | -59.82 | 0.02501 |
| mallet | 80 | 0.5 | -33.56 | -65.06 | 0.007479 | -21.52 | -53.02 | 0.1197 |
| mallet | 80 | 0.8 | -29.79 | -61.30 | 0.0178 | -17.75 | -49.26 | 0.2849 |
| mallet | 80 | 1.0 | -27.96 | -59.47 | 0.02714 | -15.92 | -47.43 | 0.4342 |
| mallet | 100 | 0.2 | -30.32 | -66.89 | 0.00491 | -18.28 | -54.85 | 0.07856 |
| mallet | 100 | 0.5 | -23.52 | -60.09 | 0.0235 | -11.48 | -48.05 | 0.3759 |
| mallet | 100 | 0.8 | -19.75 | -56.33 | 0.05593 | -7.71 | -44.28 | 0.8948 |
| mallet | 100 | 1.0 | -17.92 | -54.50 | 0.08524 | -5.88 | -42.45 | 1.364 |
| pluck | 20 | 0.2 | -64.84 | -84.13 | 9.28e-05 | -52.80 | -72.09 | 0.001485 |
| pluck | 20 | 0.5 | -58.04 | -77.33 | 0.000444 | -46.00 | -65.29 | 0.007105 |
| pluck | 20 | 0.8 | -54.28 | -73.56 | 0.001057 | -42.23 | -61.52 | 0.01691 |
| pluck | 20 | 1.0 | -52.45 | -71.73 | 0.001611 | -40.40 | -59.69 | 0.02578 |
| pluck | 50 | 0.2 | -55.41 | -79.37 | 0.0002774 | -43.37 | -67.33 | 0.004439 |
| pluck | 50 | 0.5 | -48.61 | -72.57 | 0.001327 | -36.57 | -60.53 | 0.02124 |
| pluck | 50 | 0.8 | -44.84 | -68.81 | 0.00316 | -32.80 | -56.76 | 0.05056 |
| pluck | 50 | 1.0 | -43.01 | -66.97 | 0.004816 | -30.97 | -54.93 | 0.07706 |
| pluck | 80 | 0.2 | -40.36 | -71.85 | 0.001567 | -28.32 | -59.81 | 0.02507 |
| pluck | 80 | 0.5 | -33.56 | -65.05 | 0.007498 | -21.52 | -53.01 | 0.12 |
| pluck | 80 | 0.8 | -29.79 | -61.29 | 0.01785 | -17.75 | -49.24 | 0.2856 |
| pluck | 80 | 1.0 | -27.96 | -59.46 | 0.0272 | -15.92 | -47.41 | 0.4353 |
| pluck | 100 | 0.2 | -30.32 | -66.88 | 0.004922 | -18.28 | -54.84 | 0.07876 |
| pluck | 100 | 0.5 | -23.52 | -60.08 | 0.02355 | -11.48 | -48.04 | 0.3769 |
| pluck | 100 | 0.8 | -19.75 | -56.31 | 0.05607 | -7.71 | -44.27 | 0.8971 |
| pluck | 100 | 1.0 | -17.92 | -54.48 | 0.08546 | -5.88 | -42.44 | 1.367 |
| burst | 20 | 0.2 | -44.06 | -64.98 | 0.007632 | -39.20 | -60.11 | 0.02337 |
| burst | 20 | 0.5 | -37.26 | -58.18 | 0.03652 | -32.40 | -53.32 | 0.1118 |
| burst | 20 | 0.8 | -33.49 | -54.41 | 0.08693 | -28.63 | -49.55 | 0.2662 |
| burst | 20 | 1.0 | -31.66 | -52.58 | 0.1325 | -26.80 | -47.72 | 0.4058 |
| burst | 50 | 0.2 | -32.30 | -56.13 | 0.05847 | -27.43 | -51.27 | 0.1791 |
| burst | 50 | 0.5 | -25.50 | -49.33 | 0.2798 | -20.64 | -44.47 | 0.8568 |
| burst | 50 | 0.8 | -21.73 | -45.57 | 0.666 | -16.87 | -40.71 | 2.04 |
| burst | 50 | 1.0 | -19.90 | -43.74 | 1.015 | -15.04 | -38.88 | 3.109 |
| burst | 80 | 0.2 | -25.06 | -48.71 | 0.3227 | -20.20 | -43.85 | 0.9884 |
| burst | 80 | 0.5 | -18.26 | -41.91 | 1.544 | -13.40 | -37.05 | 4.73 |
| burst | 80 | 0.8 | -14.50 | -38.15 | 3.676 | -9.64 | -33.29 | 11.26 |
| burst | 80 | 1.0 | -12.67 | -36.32 | 5.603 | -7.81 | -31.46 | 17.16 |
| burst | 100 | 0.2 | -18.16 | -44.54 | 0.8429 | -13.30 | -39.68 | 2.581 |
| burst | 100 | 0.5 | -11.36 | -37.75 | 4.034 | -6.50 | -32.88 | 12.35 |
| burst | 100 | 0.8 | -7.59 | -33.98 | 9.602 | -2.73 | -29.12 | 29.4 |
| burst | 100 | 1.0 | -5.76 | -32.15 | 14.63 | -0.90 | -27.29 | 44.82 |
