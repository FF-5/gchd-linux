# Elgato Game Capture HD — protocol documentation

The USB protocol of the Elgato Game Capture HD (`0fd9:0044`, `0fd9:004e`,
`0fd9:0051`, `0fd9:005d`) and how the `elgato_gchd` driver
([`../src/driver`](../src/driver)) uses it.

## Pages

| Page | Contents |
|---|---|
| [hardware.md](hardware.md) | Models, USB transport, mailbox, enable register, system commands (SCMD), initialization, capture start and stop, shutdown |
| [commands.md](commands.md) | Reference: control registers, bridge transactions, device registers, status values |
| [front-end.md](front-end.md) | Input routing and the sequences shared by several inputs (front end, decoder, back end, audio) |
| [encoder.md](encoder.md) | Encoder fields, bitrate, GOP, level and frame rate per output |
| [hdmi.md](hdmi.md) | HDMI input |
| [component.md](component.md) | Component input |
| [composite.md](composite.md) | Composite input (and the analog path shared with S-video) |
| [s-video.md](s-video.md) | S-video input |
| [video-output.md](video-output.md) | The stream and the V4L2 interface |

## Notation

| Notation | Meaning |
|---|---|
| `0900:0018` | 16-bit register `0018` of bank `0900`, vendor control request `0xBC` ([hardware.md §2](hardware.md#2-usb-transport)) |
| `0x9C:51 = 45` | Write `45` to register `51` of mailbox device `0x9C`; in the driver `GCHD_FE_W(d, 0x51, 0x45)` |
| Read `0x9C:6A` | Read register `6A` of device `0x9C` |
| bank `CE` | `0x9C:00 = CE` (front-end bank select, [front-end.md §1](front-end.md#1-front-end-0x9c)) |
| `v_format` | Encoder field ([encoder.md](encoder.md)); `GCHD_TC_V_FORMAT` in the driver |

Values are given as they are sent. Some devices take their values XOR a
fixed key ([commands.md §2](commands.md#2-bridge-transactions-port-0x33));
the decoded value is named where it helps. Values read back from the
device are those of a `0fd9:005d` unit; the other models may differ.

Sequences are listed in the order the driver sends them. An operation whose
effect is not documented is still listed in its place: the device needs the
whole sequence.

## Mailbox devices

| Mailbox port | Device | Role | Driver macros |
|---|---|---|---|
| `0x33` | `0x66` | On-board controller ("bridge"): own commands, relays reads and writes to the other devices | `GCHD_BRIDGE_W`, `GCHD_BRIDGE_R` |
| `0x44` | `0x88` | Analog video decoder (composite, S-video) | `GCHD_DEC_W`, `GCHD_DEC_R` |
| `0x4C` | `0x98` | Video back end | `GCHD_BE_W`, `GCHD_BE_R` |
| `0x4E` | `0x9C` | Input front end and HDMI receiver; input selector | `GCHD_FE_W`, `GCHD_FE_R` |
| via `0x33` | `0x94` | Audio (analog gain) | `GCHD_AUX_W` |

The port number appears shifted left by one bit on the wire; the device
column is that 8-bit value, used throughout this documentation.

Some registers hold values that differ between sessions, for example the
enable shadow `0900:0014` and the mailbox status `0900:001C`; these are read
and restored, never written as constants.
