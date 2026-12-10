# Install and Pair with Home Assistant

## Hardware Setup

Follow the stock OpenGarage User Manual's [Hardware Setup section](https://opengarage.github.io/OpenGarage-Firmware/1.2.4/manual/#hardware-setup) for wiring and mounting instructions. The OpenGarage-ESPHome firmware replaces the stock software setup and built-in web interface.

## Install

1. Download the ESPHome firmware file ending in `-esp8266-ota.bin` from [GitHub Releases](https://github.com/OpenGarage/OpenGarage-ESPHome/releases), under **Assets**. Check the downloaded file against its published SHA-256 checksum. Follow the stock OG [firmware update instructions](https://opengarage.github.io/OpenGarage-Firmware/#firmware-update-instructions) to upload it, but **skip their stock firmware download step and use the ESPHome `.bin` downloaded above**. Installation replaces the stock firmware, UI and cloud features.
2. After reboot, join the OpenGarage Wi-Fi access point (AP). Its name looks like `OG-ESPHome-XXXXXX`, where `XXXXXX` is the last six characters of its MAC address, excluding colons. Then open a browser and navigate to **http://192.168.4.1/**. Initial setup uses an open AP for ten minutes after power-up; work in a trusted location. Power-cycle to reopen the window if it has expired.
3. Select the 2.4 GHz Wi-Fi network you want OpenGarage to connect to and enter its password. Use manual network entry for hidden/unlisted networks. Click **Save and connect**.
4. **IMPORTANT:** Click **Download private details** to save the admin password, HA encryption key and Security+ 2.0 client ID. Keep this file private. Then click **I've saved these — connect** to test the Wi-Fi connection. Stay on the setup network until the page shows the hostname and numeric IP address.
5. Click **Finish WiFi Setup** to save and restart. Join your home Wi-Fi and open either displayed address. If name discovery fails, find the device in your router's client list or use the [Audible IP Report](recovery.md).

**NOTE:** If the connection test fails, the setup AP stays available and you can retry after about 45 seconds. A provisioned controller that cannot reconnect with its saved Wi-Fi settings starts a fallback AP after about 90 seconds. The fallback AP uses your generated admin password. During first-use setup and Wi-Fi recovery, a physical tap can test the dry-contact relay. Network door controls resume after setup.

## Home Assistant

In **Settings → Devices & Services**, add the discovered ESPHome device and paste the saved HA encryption key. If discovery fails, add the ESPHome integration manually using OG's IP address (native API port **6053**).

The key can also be retrieved from `http://DEVICE-IP/og/setup`, using username **admin** and the generated password in the downloaded private-details file. Each device generates its own credentials; do not reuse one device's credentials on another.

Check **Hardware Version** and **Protocol Configuration**. If you have OpenGarage v2.3+, use **Opener Protocol** to select the protocol that matches your garage door opener. Restart, then verify sensing, calibration and warning audibility before supervised use. See [Operation](operation.md). The device page is usable immediately; the [Dashboard Templates](dashboard.md) are optional and must be added manually.

<img src="images/home-assistant-device.jpg" alt="OpenGarage device page in Home Assistant showing device information, controls and sensors" width="560">

## Device Web Interface

The homepage shows controls, sensors, garage configuration and diagnostics. **Open setup** leads to `/og/setup` for HA pairing details, firmware uploads and Wi-Fi administration. Both pages use the same admin authentication. A browser may cache authentication, so repeated password prompts are not guaranteed; close the browser session or use a private window when using a shared computer.

<img src="images/web-dashboard.jpg" alt="OpenGarage built-in web dashboard showing controls, sensors, protocol selection and vehicle distance threshold" width="800">

To change Wi-Fi while connected, enter the new SSID and password under **Change WiFi Settings**. Station mode uses manual entry; AP setup/recovery offers the network list. Follow the displayed `.local` address after reconnecting to the new network, or consult the router. Never expose the device's web/API/OTA ports directly to the Internet. Use securely configured HA remote access instead.

<img src="images/device-setup.jpg" alt="OpenGarage Setup and Update page with Home Assistant pairing, firmware update and Wi-Fi settings; encryption key removed" width="560">
