# Configuration

The agent reads these files when it runs. It finds this folder through `--config`, then `$BB_CONFIG`, then `../share/bb` from the program.

| File | Contents |
| --- | --- |
| [`bb.mrsd`](bb.mrsd) | BB's MRS device tree without anything connected ([format](https://github.com/Redestroy/MRS/blob/spatial-3d/MRS_Projects/Spatial3D/spec/04_Devices_and_Ports.md)) |
| [`ports.txt`](ports.txt) | The ports the agent scans, and which of them are inside BB |
| [`tasks/`](tasks/) | Task sets for `task load` ([commands](../agent/tasks/README.md)) |

This repository is public: no keys, addresses or serial numbers here.
