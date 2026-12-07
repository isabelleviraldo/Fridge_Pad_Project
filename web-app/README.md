# Connecting the Fridge Pad

The Raspberry Pi stores the shopping list. The ESP32 e-ink display and the web
app both connect to it over the same Wi-Fi network: your home router or a phone
hotspot.

```
 ESP32 + e-ink display ----+
                           +--> Raspberry Pi, port 5001
 Phone or computer --------+    (Flask server + SQLite database)
```

The ESP32 and web app don't talk to each other directly. The Pi also serves the
web app, so there's nothing to install on phones or computers. After setup,
everything works without internet access as long as the router or hotspot is
on.

The web app also includes a Photo Gallery. Photos are uploaded from the web
app, stored in `temp_api_call/photos/`, and converted by the Pi into small
black-and-white thumbnails for the e-ink display. The display can browse the
gallery but does not upload photos.

Devices find the Pi by its hostname, `rpi4-0.local`, so you don't need to know
or fix its IP address.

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
- **Using a phone hotspot?** Phone hotspots often default to 5 GHz, so make it
  use 2.4 GHz for the ESP32. On an iPhone, turn on **Maximize Compatibility** in
  Settings → Personal Hotspot. On Android, set the hotspot's band to 2.4 GHz.
- You need Python 3 on the Pi, and the Arduino IDE with Espressif's **esp32**
  board package on your computer.
- These steps assume the display and touch panel are already wired to the
  ESP32. The pins are listed in `e-ink-display-arduino-ws.ino`.

## 1. Set up the Raspberry Pi

1. Connect the Pi to your network and find its hostname and IP address:

   ```bash
   hostname       # e.g. RPI4-0
   hostname -I    # e.g. 172.17.90.30
   ```

   These steps use the hostname `rpi4-0`, so the Pi's address on the network
   is `rpi4-0.local`. If your hostname is different, use yours (in lowercase)
   everywhere you see `rpi4-0`. The IP address is called `<pi-ip>` below. If
   `hostname -I` shows more than one, use the IPv4 address on your Wi-Fi.

2. From a computer on the same network, check that the hostname works:

   ```bash
   ping rpi4-0.local
   ```

   If you get replies, you're set. The IP address can change (phone hotspots
   often hand out a new one) and everything will still find the Pi.

   If `ping` can't find `rpi4-0.local`, your network is blocking mDNS, the
   system that makes `.local` names work. Use `<pi-ip>` instead of
   `rpi4-0.local` in the steps below, and keep the IP from changing: on a home
   router, **reserve that IP for the Pi** (often called a DHCP reservation).
   Most phone hotspots can't do this, so you'll need to update the ESP32 if the
   IP changes.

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

4. Install Flask and Pillow in a virtual environment. This step needs internet access:

   ```bash
   python3 -m venv ~/fridge-pad-venv
   ~/fridge-pad-venv/bin/pip install -r ~/Fridge_Pad_Project/temp_api_call/requirements.txt
   ```

   If `venv` is missing, run:

   ```bash
   sudo apt install python3-venv
   ```

   Then try again.

5. Start the server:

   ```bash
   cd ~/Fridge_Pad_Project/temp_api_call
   ~/fridge-pad-venv/bin/python app.py
   ```

   It creates the database if there isn't one. Leave this terminal open for
   now. Once everything works, you can start the server automatically.

   The server prints the addresses it's listening on, such as:

   ```text
   Running on http://172.17.90.30:5001
   ```

   Each request from another device is logged in this terminal.

6. From **another device** on the network, open:

   ```text
   http://rpi4-0.local:5001/health
   ```

   You should see:

   ```json
   {"status":"ok"}
   ```

   If not, try:

   ```text
   http://<pi-ip>:5001/health
   ```

## 2. Open the web app

On a phone or computer on the same network, open:

```text
http://rpi4-0.local:5001/
```

If that doesn't load, use:

```text
http://<pi-ip>:5001/
```

Some Android phones cannot open `.local` addresses.

**Type the `http://` part.** The server does not support `https`, and some
browsers switch to `https` if you leave it out.

Do not open `index.html` directly. It has to come from the Pi to work.

The web app uses the address you opened it from, so there is no IP address to
set in the web files.

The web app supports:

- Viewing the shopping list
- Adding shopping-list items
- Removing shopping-list items
- Opening the Photo Gallery
- Uploading JPG, PNG, and WebP photos
- Viewing uploaded photos in a grid
- Navigating between the shopping list and Photo Gallery

Uploaded photos are stored in:

```text
temp_api_call/photos/
```

The original photos are stored on the Raspberry Pi. The web app displays the
original images, while the e-ink display receives black-and-white thumbnails.

## 3. Connect the ESP32

1. Open:

   ```text
   e-ink-display-arduino-ws/e-ink-display-arduino-ws.ino
   ```

   in the Arduino IDE.

   Keep all files in that folder together.

2. In the `ShoppingListApi.h` tab, set your Wi-Fi details and how to find the
   Pi:

   ```cpp
   static const char* SHOPPING_WIFI_SSID = "your-wifi-name";
   static const char* SHOPPING_WIFI_PASSWORD = "your-wifi-password";
   static const char* SHOPPING_PI_HOSTNAME = "rpi4-0";
   static const uint16_t SHOPPING_PI_PORT = 5001;
   static const char* SHOPPING_PI_FALLBACK_IP = "<pi-ip>";
   ```

3. Upload the sketch to the ESP32.

4. Open the Serial Monitor at:

   ```text
   115200 baud
   ```

   A successful start includes:

   ```text
   WiFi connected. ESP32 IP: ...
   Resolving rpi4-0.local ...
   Pi found at 172.17.90.30
   E-paper GUI ready
   ```

5. Touch the display to wake it.

The e-ink display supports:

- Shopping-list viewing
- Adding shopping-list items
- Removing shopping-list items
- Opening the Photo Gallery
- Viewing four photo thumbnails per page
- Moving between gallery pages
- Returning to the shopping list

The e-ink display cannot upload photos. Uploading is available only through the
web app.

## 4. Test everything together

1. Add `TEST WEB` in the web app.

   Wake the display. The item should appear.

2. Add `TEST PAD` on the display.

   The item should eventually appear in the web app.

3. Open the Photo Gallery from the web app.

4. Upload a photo.

5. Wake the e-ink display and open the Photo Gallery.

6. The photo should appear as a black-and-white thumbnail.

7. Test the gallery arrows.

8. Return to the shopping list and verify that the shopping-list features still
   work.

## Item limits

The server accepts:

- Letters `A-Z`
- Numbers `0-9`
- Spaces
- `-`
- `+`

Other rules:

- Lowercase letters become uppercase.
- Each shopping-list item can contain up to 27 characters.
- The shopping list can contain up to 30 items.
- Uploaded photos can be up to 8 MB.
- Supported image formats are JPG, PNG, and WebP.

## Optional: start the server automatically

This makes the server start when the Pi turns on and restart if it crashes.

1. Stop the server:

   ```text
   Ctrl+C
   ```

2. Create a service file:

   ```bash
   sudo nano /etc/systemd/system/fridge-pad.service
   ```

3. Paste this in and replace `YOUR_USER` with your Pi username:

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

4. Enable the service:

   ```bash
   sudo systemctl daemon-reload
   sudo systemctl enable --now fridge-pad
   ```

5. Check its status:

   ```bash
   systemctl status fridge-pad
   ```

To view server logs:

```bash
journalctl -u fridge-pad -f
```

After changing `app.py`, restart the service:

```bash
sudo systemctl restart fridge-pad
```

## Troubleshooting

### The web page does not load

Make sure the server is running:

```bash
cd ~/Fridge_Pad_Project/temp_api_call
~/fridge-pad-venv/bin/python app.py
```

Then check:

```text
http://rpi4-0.local:5001/health
```

If that does not work, find the Pi's IP:

```bash
hostname -I
```

Then try:

```text
http://<pi-ip>:5001/health
```

### The web app shows `OFFLINE`

Check that:

- The Flask server is running.
- Your device is on the same Wi-Fi network as the Pi.
- You are using port `5001`.
- You typed `http://`, not `https://`.

### The gallery does not show photos

Check that:

```text
temp_api_call/photos/
```

exists and contains the uploaded photo.

Also confirm that the photo was uploaded as:

- JPG
- PNG
- WebP

Restart the server after installing Pillow:

```bash
source ~/fridge-pad-venv/bin/activate
python -m pip install -r ~/Fridge_Pad_Project/temp_api_call/requirements.txt
```

### The e-ink display cannot load photos

Check:

- The Pi server is running.
- The ESP32 is on the same network.
- `SHOPPING_PI_HOSTNAME` is correct.
- `SHOPPING_PI_FALLBACK_IP` is current.
- The Serial Monitor does not show `GET list failed`.

### The display shows old data

Let the display go idle, then touch it to wake it. The display reloads the
shopping list when it wakes.

### The server says the port is already in use

Another server is already running. Stop it with:

```bash
sudo systemctl stop fridge-pad
```

Or stop the terminal process with:

```text
Ctrl+C
```

## Security

There is no login, so anyone on your local network can view and change the
shopping list and upload photos.

The connection is not encrypted. Only use this on a network you trust.

Do **not** forward port `5001` on your router or make the Raspberry Pi
accessible from the public internet.

Do not commit your real Wi-Fi password in `ShoppingListApi.h`.

## Back up the project data

Stop the server:

```text
Ctrl+C
```

Back up the shopping-list database:

```bash
cp temp_api_call/shopping_list.sqlite3 ~/shopping_list.sqlite3.backup
```

Back up uploaded photos:

```bash
cp -R temp_api_call/photos ~/fridge-pad-photos.backup
```

Then restart the server when finished.