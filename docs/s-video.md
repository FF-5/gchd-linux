# S-video input

S-video (V4L2 input 3) uses the analog path of composite: status
registers, source detection, capture start, mode changes, output sizes and
picture settings are described in [composite.md](composite.md). Notation:
[README.md](README.md).

## Differences from composite

| Item | S-video | Composite |
|---|---|---|
| `0x88:02` | `DC` | `C9` |
| Input route | `02 = DC`, `14 = D2`, `28 = 88` before the route ([front-end.md §4](front-end.md#4-route-for-composite-and-s-video-gchd_prepare_analog_detection)) | `02 = C9` only when the decoder was set for S-video |
| `0x88:02` at the capture start | `DC` | `C9` |

Everything else is the same as for composite: enable register `03 0E`,
input selector `44` or `EC`, back-end tables, encoder values. A 240p or 288p
source is encoded as 720 × 480 or 720 × 576 interlaced.

The decoder keeps the S-video setting while the device has power; the
driver tracks it (`dec_svideo`) and writes the composite path back when
composite is selected afterwards.
