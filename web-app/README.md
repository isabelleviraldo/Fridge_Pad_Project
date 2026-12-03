# Connecting the Fridge Pad

The Raspberry Pi stores the shopping list. The ESP32 e-ink display and the web
app both connect to it over your home Wi-Fi.

```
 ESP32 + e-ink display ----+
                           +--> Raspberry Pi, port 5001
 Phone or computer --------+    (Flask server + SQLite database)
```

The ESP32 and web app don't talk to each other directly. The Pi also serves the
web app, so there's nothing to install on phones or computers. After setup,
everything works without internet access as long as your router is on.

| Part | Files |
|---|---|
| Pi server | `temp_api_call/app.py` |
| Web app | `web-app/` |
| ESP32 firmware | `e-ink-display-arduino-ws/` |

Set up the Pi first, then the web app, then the ESP32.

## Before you start

- Put all the devices on the **same local network**. Don't use a guest network,
  since these often stop devices from reaching each other.
- The ESP32 needs **2.4 GHz** Wi-Fi. The Pi, phones and computers can use 5 GHz
  or Ethernet if it's part of the same local network.
- You need Python 3 on the Pi, and the Arduino IDE with Espressif's **esp32**
  board package on your computer.
- These steps assume the display and touch panel are already wired to the
  ESP32. The pins are listed in `e-ink-display-arduino-ws.ino`.

## 1. Set up the Raspberry Pi

1. Connect the Pi to your network and find its IP address:

   ```bash
   hostname -I
   ```

   If it shows more than one, use the IPv4 address for your home network. It
   often starts with `192.168.` or `10.`. These steps call it `<pi-ip>`.

2. In your router's settings, **reserve that IP address for the Pi** (often
   called a DHCP reservation). The address is built into the ESP32 firmware, so
   the display can't connect if it changes.

3. Copy the project to the Pi. These steps use `~/Fridge_Pad_Project`, so change
   the paths if yours is somewhere else. Keep these two folders side by side,
   because the server loads the web app from `../web-app`:

   ```
   Fridge_Pad_Project/
   ├── temp_api_call/
   └── web-app/
   ```

   **If you're updating a Pi that already has a list**, stop the old server and
   keep `temp_api_call/shopping_list.sqlite3`. That file is your list.

4. Install Flask in a virtual environment. This step needs internet access:

   ```bash
   python3 -m venv ~/fridge-pad-venv
   ~/fridge-pad-venv/bin/pip install -r ~/Fridge_Pad_Project/temp_api_call/requirements.txt
   ```

   If `venv` is missing, run `sudo apt install python3-venv` and try again.

5. Start the server:

   ```bash
   cd ~/Fridge_Pad_Project/temp_api_call
   ~/fridge-pad-venv/bin/python app.py
   ```

   It creates the database if there isn't one. Leave this terminal open for
   now. Once everything works, you can
   [start the server automatically](#optional-start-the-server-automatically).

6. From **another device** on the network, open `http://<pi-ip>:5001/health`.
   You should see `{"status":"ok"}`. If not, see [Troubleshooting](#troubleshooting)
   before continuing.

## 2. Open the web app

On a phone or computer on the same network, open:

```
http://<pi-ip>:5001/
```

Use `http`, not `https`. You should see your list, or `LIST EMPTY`. You can add
the page to your phone's home screen to make it easier to open.

Don't open `index.html` directly. It has to come from the Pi to work. The web
app uses the address you opened it from, so there's no IP address to set in its
files.

## 3. Connect the ESP32

1. Open `e-ink-display-arduino-ws/e-ink-display-arduino-ws.ino` in the Arduino
   IDE. Keep all the files in that folder together.

2. In the `ShoppingListApi.h` tab, set your Wi-Fi details and how to find the Pi:

   ```cpp
   static const char* SHOPPING_WIFI_SSID = "your-wifi-name";
   static const char* SHOPPING_WIFI_PASSWORD = "your-wifi-password";
   static const char* SHOPPING_PI_HOSTNAME = "rpi4-0";
   static const uint16_t SHOPPING_PI_PORT = 5001;
   static const char* SHOPPING_PI_FALLBACK_IP = "<pi-ip>";
   ```

   The ESP32 finds the Pi by its hostname over mDNS (`rpi4-0.local`), so the
   display keeps working when the Pi gets a new IP address. Set
   `SHOPPING_PI_HOSTNAME` to the output of `hostname` on the Pi, without
   `.local`. To check that mDNS works on your network, run `ping rpi4-0.local`
   from a computer on the same Wi-Fi.

   `SHOPPING_PI_FALLBACK_IP` is used only if the mDNS lookup fails, for example
   on a hotspot that blocks it. Set it to `""` to turn it off.

   > **Don't commit your real Wi-Fi password.** Git tracks this file, so check
   > your changes before you commit or push. Removing a password later doesn't
   > remove it from Git history. If it was shared with people you don't trust,
   > change it.

3. Connect the ESP32 by USB, choose your board and port, and upload the sketch.
   The Wi-Fi and HTTP libraries come with the esp32 board package.

4. Open the Serial Monitor at **115200 baud** and reset the ESP32. A successful
   start includes:

   ```
   WiFi connected. ESP32 IP: ...
   E-paper GUI ready
   ```

   Also check that there's **no `GET list failed` message**. `E-paper GUI ready`
   appears even if the ESP32 can't reach the Pi.

If the Pi's address or your Wi-Fi details change, update this file and upload
the sketch again.

## 4. Test everything together

The display starts on its idle screen. Touch it to wake it and load the latest
list.

1. **Web app to display:** add `TEST WEB` in the web app. With the display on
   its idle screen, touch it to wake it. `TEST WEB` should appear. Use the
   arrows if the list has more than 5 items.
2. **Display to web app:** add `TEST PAD` on the display. If the web app is
   open, it should appear there within a few seconds.
3. **Removing items:** remove `TEST PAD` in the web app and `TEST WEB` on the
   display. Let the display go idle, then wake it. Both items should be gone
   from both places.

### When changes appear

| Device | When it loads the list |
|---|---|
| Web app | When opened, after an add or remove, and about every 3 seconds while visible |
| Display | At startup, when woken from idle, and after an add or delete made on it |

If someone is already using the display, changes made in the web app **won't
appear right away**. The display goes idle after 60 seconds without a touch.
Touch it again to load the latest list.

### Item limits

The server only accepts what the display can show:
- `A-Z`, `0-9`, spaces, `-` and `+`; lowercase letters become uppercase
- Up to 27 characters per item
- Up to 30 items

## Optional: start the server automatically

This makes the server start when the Pi turns on and restart if it crashes.

1. Press `Ctrl+C` to stop the server you started earlier. If your Pi already
   starts it another way, turn that off too. Only one server can use port 5001.

2. Create a service file:

   ```bash
   sudo nano /etc/systemd/system/fridge-pad.service
   ```

3. Paste this in and replace `YOUR_USER` in all three places with your Pi
   username (run `whoami` to find it). Change the project path if needed:

   ```ini
   [Unit]
   Description=Fridge Pad server
   After=network.target

   [Service]
   User=YOUR_USER
   WorkingDirectory=/home/YOUR_USER/Fridge_Pad_Project/temp_api_call
   ExecStart=/home/YOUR_USER/fridge-pad-venv/bin/python app.py
   Restart=on-failure

   [Install]
   WantedBy=multi-user.target
   ```

4. Turn it on and check that it says `active (running)`:

   ```bash
   sudo systemctl daemon-reload
   sudo systemctl enable --now fridge-pad
   systemctl status fridge-pad
   ```

To see the server logs, run `journalctl -u fridge-pad -f`. After changing
`app.py`, run `sudo systemctl restart fridge-pad`.

## Troubleshooting

**Start with this check:** open `http://<pi-ip>:5001/health` on your phone. If
it works, the server is running and your phone can reach it. If only the display
has a problem, check the ESP32's settings and Wi-Fi connection.

| Problem | What to try |
|---|---|
| `/health` doesn't load | Check that the server is running, the IP address is right, and you used `http` and port 5001. Make sure your phone isn't using mobile data, a VPN or guest Wi-Fi. Turn off client isolation (also called AP isolation) on the router. If the Pi has a firewall, allow port 5001 from your local network. |
| `/health` works, but the main page shows `Not Found` | Make sure the Pi has the updated `app.py`, and that `web-app/` is next to `temp_api_call/`. Then restart the server. |
| The server says the address or port is already in use | Another copy is probably running. Stop it first. If you set up automatic startup, run `sudo systemctl stop fridge-pad`. |
| The web app shows `OFFLINE` | Check the server and network. The page keeps trying to reconnect. |
| The Serial Monitor says `WiFi connection failed.` | Check the Wi-Fi name and password (both are case-sensitive), the signal, and that 2.4 GHz is on. If your Wi-Fi only allows WPA3, try WPA2 or mixed WPA2/WPA3. |
| The Serial Monitor says `GET list failed:` | A negative number means the request failed, so check that the server is running and that the Serial Monitor shows the right IP after `Pi found at` or `Using fallback Pi IP`. If it says `mDNS lookup failed.`, check `SHOPPING_PI_HOSTNAME`, or set `SHOPPING_PI_FALLBACK_IP`. `404` usually means the address is wrong, often because `/api` is missing. For `500`, check the server's terminal or logs. |
| The display shows `MILK`, `EGGS` and `BREAD`, but the web app doesn't | These are sample items, shown when the display can't load the list at startup. They aren't saved on the Pi. Fix the connection, then wake the display from idle or reset it. |
| The display has an old list | Let it go idle, then wake it. If the list is still old, check the Serial Monitor. The display keeps its last list if it can't reach the Pi. |
| An item added on the display disappears | The Pi may not have saved it. In the Serial Monitor, `ADD response: 201` means it was saved and `409` means the list is full. A negative number means the display didn't get a reply, so check the web app before adding it again. |
| An older item has blanks on the display | It has characters the display can't show. Remove it in the web app, then add it again. |
| Uploading from Linux fails because `arduino.h` can't be found | In `i2c.cpp`, change `#include <arduino.h>` to `#include <Arduino.h>`. |

To change the port, edit it in `app.py`, then use the same port in the web
address and in `SHOPPING_PI_PORT`. Avoid port 5000 if you test the server on a
Mac, because AirPlay Receiver uses it. To point the ESP32 at a Mac instead of
the Pi, set `SHOPPING_PI_HOSTNAME` to the Mac's local hostname.

## Security

There's no login, so anyone on your network can view and change the list. The
connection isn't encrypted either. Only use this on a network you trust, and
**don't forward port 5001 on your router** or make the Pi accessible from the
internet.

## Back up the list

Stop the server, copy `temp_api_call/shopping_list.sqlite3` somewhere safe, then
start the server again.
