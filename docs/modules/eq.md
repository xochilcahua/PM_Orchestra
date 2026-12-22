# EQ

Four Cytomic SVF sections in series: Low Shelf, Bell 1, Bell 2, High Shelf. Shelves use Q 0.7071. At all Gains 0 dB every section is transparent.

Left and Right use the same Parameters and separate state. An uncabled Right Inlet copies Left at the port, and the Module then writes Left's output to the Right Outlet without running the right chain.

A Lane reset clears only that Lane's Left and Right chains; the shared Right-connected flag is not changed by a reset, so other Lanes keep their right state.
