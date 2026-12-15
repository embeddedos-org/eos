# Product Profiles

A product profile is a header in `products/` that sets `EOS_ENABLE_*` flags. Selecting one decides which HAL peripherals and services are compiled into the build.

```bash
cmake -B build -DEOS_PRODUCT=iot
cmake --build build
```

## How selection works

```mermaid
flowchart LR
  A["-DEOS_PRODUCT=iot"] --> B["CMake defines<br/>EOS_PRODUCT_IOT"]
  B --> C["eos_config.h includes<br/>products/iot.h"]
  C --> D["EOS_ENABLE_WIFI 1<br/>EOS_ENABLE_OTA 1 …"]
  D --> E["Gated sources<br/>compile in"]
```

- [`include/eos/eos_config.h`](https://github.com/embeddedos-org/eos/blob/master/include/eos/eos_config.h) defaults every flag to `0`.
- With **no product selected**, gated modules compile to empty objects. A test build without a product turns on a fixed set (multicore, net, power, OTA, sensor, filesystem, motor control) so the suite links.
- `vbox_test` is the profile for host-side testing.

In code, test the flag rather than the product:

```c
#include <eos/eos_config.h>

#if EOS_ENABLE_BLE
    /* BLE-specific code */
#endif
```

## Selectable profiles (42)

"Features on" counts the `EOS_ENABLE_*` flags the header sets to `1`.

| Profile | Description | Features on |
|---|---|---|
| `adapter` |  | 10 |
| `aerospace` |  | 14 |
| `ai_edge` |  | 23 |
| `automotive` |  | 18 |
| `autonomous` |  | 27 |
| `banking` |  | 19 |
| `cockpit` |  | 24 |
| `computer` |  | 31 |
| `crypto_hw` |  | 18 |
| `diagnostic` |  | 23 |
| `drone` |  | 24 |
| `ev` |  | 32 |
| `fitness` |  | 17 |
| `gaming` |  | 25 |
| `gateway` |  | 14 |
| `ground_control` |  | 23 |
| `hmi` |  | 19 |
| `industrial` |  | 13 |
| `infotainment` |  | 28 |
| `iot` |  | 18 |
| `medical` |  | 14 |
| `mobile` |  | 20 |
| `plc` |  | 19 |
| `pos` |  | 21 |
| `printer` |  | 21 |
| `robot` |  | 15 |
| `router` |  | 19 |
| `satellite` |  | 14 |
| `security_cam` |  | 22 |
| `server` |  | 23 |
| `smart_home` |  | 21 |
| `smart_tv` |  | 23 |
| `space_comm` |  | 19 |
| `telecom` |  | 25 |
| `telemedicine` |  | 23 |
| `thermostat` |  | 19 |
| `vacuum` |  | 9 |
| `vbox_test` |  | 23 |
| `voice` |  | 12 |
| `watch` |  | 13 |
| `wearable` |  | 18 |
| `xr_headset` |  | 27 |

For example, `iot` enables: `ADC` `BLE` `CELLULAR` `CRYPTO` `FILESYSTEM` `FLASH` `GPIO` `I2C` `NET` `OTA` `POWER` `RTC` `SENSOR` `SPI` `TIMER` `UART` `WDT` `WIFI`.

Open the header to see the exact set for any profile: `products/<name>.h`.

## Headers that are present but not selectable (6)

These files exist in `products/`, but `eos_config.h` has no `#elif` for them, so `-DEOS_PRODUCT=<name>` does not load them.

| Header | Description | Features on |
|---|---|---|
| `products/cast_device.h` | — | 25 |
| `products/desktop.h` | *(empty file)* | 0 |
| `products/home_camera.h` | — | 22 |
| `products/iptv_stb.h` | — | 22 |
| `products/smart_speaker.h` | — | 14 |
| `products/tv_os.h` | — | 28 |

## Choosing a profile

| Building… | Start from |
|---|---|
| A sensor node with a radio | `iot`, `smart_home`, `thermostat` |
| A wearable | `watch`, `wearable`, `fitness` |
| Something with motors | `robot`, `drone`, `printer`, `vacuum`, `ev` |
| A networked box | `gateway`, `router`, `telecom` |
| A display product | `hmi`, `cockpit`, `infotainment`, `smart_tv`, `xr_headset` |
| Industrial control | `industrial`, `plc`, `automotive` |
| Regulated domains | `medical`, `diagnostic`, `telemedicine`, `aerospace`, `satellite` |
| Payment or key handling | `pos`, `banking`, `crypto_hw` |
| Compute | `server`, `computer`, `ai_edge` |
| Running the tests | `vbox_test` |

> [!NOTE]
> A profile name describes a feature selection, not a certification or a validated product. Enabling `EOS_ENABLE_BLE` compiles the BLE API in; whether a working BLE driver sits behind it depends on the HAL backend. See [HAL and Drivers](HAL-and-Drivers).

## Creating your own

1. Create `products/my_device.h`:

   ```c
   #define EOS_PRODUCT_NAME    "my_device"

   #define EOS_ENABLE_GPIO     1
   #define EOS_ENABLE_UART     1
   #define EOS_ENABLE_I2C      1
   #define EOS_ENABLE_SENSOR   1
   #define EOS_ENABLE_OTA      1
   ```

2. Register it in `include/eos/eos_config.h`:

   ```c
   #elif defined(EOS_PRODUCT_MY_DEVICE)
   #   include "products/my_device.h"
   ```

3. Build it: `cmake -B build -DEOS_PRODUCT=my_device && cmake --build build`
4. If you are contributing it, add the profile to the CI matrix in `.github/workflows/ci.yml`.

## Good to know

- CI builds `medical` and `aerospace` on every push and pull request. The nightly workflow builds `robot`, `gateway`, `medical`, `automotive`, `iot` and `aerospace`; the weekly workflow builds a longer list.
- The help string for `EOS_PRODUCT` in `CMakeLists.txt` lists 41 names; it omits `vbox_test`, which is selectable all the same.
- Older documents in the repository quote per-profile binary sizes. No reproducible measurement backs them. The one recorded footprint is on [Boards and Toolchains](Boards-and-Toolchains#footprint).
