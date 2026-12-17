# insta360-air-usb

Portable user-space C11 USB driver, Dual-Fisheye to Equirectangular stitcher, V4L2 loopback bridge, and CLI tool for the **Arashi Vision Insta360 Air** 360° USB camera (`2e1a:1000`), built on `libusb-1.0` and `libturbojpeg`.

---

## Hardware & USB Protocol Overview

The Insta360 Air is a compact dual-fisheye 360° camera powered by an Ambarella SoC. Over USB 2.0 High-Speed it exposes a composite UVC 1.0 interface collection alongside three Ambarella / Insta360 vendor-specific Extension Units (XUs) and can switch dynamically into Mass Storage (`070a:4026`) or Ambarella Simple Vendor Class (`4255:1234`) modes.

### USB Identity & Modes

| Mode | VID:PID | Interface / Class | Description |
| :--- | :--- | :--- | :--- |
| **UVC (Default)** | `2e1a:1000` | `0xEF / 0x02 / 0x01` (IAD) | Arashi Vision Insta360 Air Dual-Fisheye Video & Control |
| **MSC** | `070a:4026` | Mass Storage | Ambarella A9 Platform FAT volume (`INSTA360`, `A:\`) |
| **Simple Vendor** | `4255:1234` | `0xFF / 0xFF` | Ambarella Simple Class (Bulk OUT `0x01`, Bulk IN `0x82`) |

### UVC Topology & Endpoints (`2e1a:1000`)

- **Interface 0 (`0x0E / 0x01` - VideoControl)**:
  - Device clock frequency: `144,000,000 Hz` (144 MHz)
  - Interrupt IN Endpoint `0x83` (64-byte max packet, interval 8)
  - **Input Terminal 1 (`0x0201` `ITT_CAMERA`)** -> **Processing Unit 3** -> **Extension Unit 5** -> **Extension Unit 6** -> **Extension Unit 2** -> **Output Terminal 4 (`0x0101` `TT_STREAMING`)**
- **Interface 1 (`0x0E / 0x02` - VideoStreaming)**:
  - **Bulk IN Endpoint `0x81`** (`wMaxPacketSize = 512` bytes)
  - Still Capture Method 2 supported (4 size patterns: `3008x1504`, `1920x1080`, `1280x720`, `640x480`)

### Supported Video Formats & Frame Presets

| Preset Enum | Codec | Format Index | Frame Index | Resolution | FPS | Frame Interval (`100ns`) |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| `INSTA360_AIR_MODE_MJPEG_3008x1504_30FPS` | MJPEG | 1 | 3 (Default) | `3008 x 1504` | 30 | `0x00051615` |
| `INSTA360_AIR_MODE_MJPEG_2176x1088_30FPS` | MJPEG | 1 | 2 | `2176 x 1088` | 30 | `0x00051615` |
| `INSTA360_AIR_MODE_MJPEG_1472x736_30FPS` | MJPEG | 1 | 1 | `1472 x 736` | 30 | `0x00051615` |
| `INSTA360_AIR_MODE_H264_2560x1280_30FPS` | H.264 | 2 | 2 | `2560 x 1280` | 30 | `0x00051615` |
| `INSTA360_AIR_MODE_H264_1920x960_30FPS` | H.264 | 2 | 1 | `1920 x 960` | 30 | `0x00051615` |

### Processing Unit (PU 3) & Vendor Extension Units (XU 2, 5, 6)

- **Processing Unit (`bUnitID = 0x03`, `bmControls = 0x7F 0x15`)**:
  Supports Brightness (`0x02`), Contrast (`0x03`), Hue (`0x06`), Saturation (`0x07`), Sharpness (`0x08`), Gamma (`0x09`), White Balance Temperature (`0x0A`), White Balance Auto (`0x0B`), Backlight Compensation (`0x01`), and Power Line Frequency (`0x05`).
- **Extension Unit 6 (`bUnitID = 0x06`, GUID `{FAF1672D-B71B-4793-8C91-7B1C9B7F95F8}`)**:
  Shared Insta360 Ambarella XU providing device serial number readback (Selector `12`), active mode string readback (Selector `10`), tone curve configuration (Selector `16`), and runtime USB mode switching (Selector `17`: `0=uvc`, `1=photo`, `2=msc`, `3=simple`).
- **Extension Unit 5 (`bUnitID = 0x05`, GUID `{B42153BD-35D6-45CA-B203-4E0149B301BC}`)** & **Extension Unit 2 (`bUnitID = 0x02`, GUID `{BFFF09E1-E40B-42C9-9582-90FE23C07388}`)**:
  Accessible via `insta360_air_xu_query()`.

---

## Building & Testing

### Prerequisites

On Ubuntu / Debian:
```bash
sudo apt-get update
sudo apt-get install -y cmake gcc pkg-config libusb-1.0-0-dev libturbojpeg0-dev
```

### Build with CMake

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Run the Test Suite

```bash
ctest --test-dir build --output-on-failure
```

### Install Linux `udev` Rules (Non-Root USB Access)

```bash
sudo cp udev/99-insta360-air.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

---

## CLI Usage (`insta360-air-cli`)

```bash
# List connected Insta360 Air devices across UVC, MSC, and Simple modes
./build/insta360-air-cli list

# Query device descriptors, XU serial/mode, and all Processing Unit control ranges
./build/insta360-air-cli info

# Read or adjust image quality controls (brightness, contrast, hue, saturation, sharpness, gamma, wb_temp, wb_auto)
./build/insta360-air-cli ctrl brightness
./build/insta360-air-cli ctrl brightness 10
./build/insta360-air-cli ctrl wb_auto 1

# Capture a 3008x1504 stitched equirectangular 360 JPEG snapshot
./build/insta360-air-cli snap --stitch -o equirect_360.jpg

# Capture or stream a steerable Virtual Pinhole Camera view (direct Dual-Fisheye -> Rectilinear)
./build/insta360-air-cli snap --virtual-view --yaw 45 --pitch 15 --fov 90 -w 1280 -h 720 -o virtual_view.jpg
./build/insta360-air-cli stream -p mjpeg_3008 --virtual-view --yaw 0 --pitch 0 --fov 90 -w 1280 -h 720 --v4l2 /dev/video2

# Stream 3008x1504@30fps MJPEG, stitch to equirectangular in real time, and output to a V4L2 loopback webcam
./build/insta360-air-cli stream -p mjpeg_3008 --stitch --v4l2 /dev/video2

# Stream 2560x1280@30fps H.264 directly to a file or pipe to FFmpeg / mpv
./build/insta360-air-cli stream -p h264_2560 -o - | mpv -

# Offline stitch a dual-fisheye JPEG image, render a virtual view, or export FFmpeg remap PGM lookup tables
./build/insta360-air-cli stitch -i raw_fisheye.jpg -o stitched_equirect.jpg
./build/insta360-air-cli view -i raw_fisheye.jpg -o rect_view.jpg --yaw 30 --pitch -10 --fov 85 -w 1280 -h 720
./build/insta360-air-cli stitch --export-pgm insta360_air_3008 -w 3008 -h 1504
```
