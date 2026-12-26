# NodeMCU (ESP8266) FreeRTOS Task Queue System

- This project demonstrates a real-time task-queueing system on a NodeMCU (ESP8266) using the `ESP8266_RTOS_SDK` and FreeRTOS. Three push buttons enqueue timed tasks (2 s, 3 s, and 5 s) into a 7-slot FIFO queue processed sequentially by a worker task, while a fourth high-priority button immediately aborts the active task and flushes the queue. Four LEDs provide real-time visual feedback by displaying the current queue count in 3-bit binary alongside a dedicated queue-full indicator.

---

## Hardware Connections

| NodeMCU Pin | ESP8266 GPIO | Component | Function |
| :--- | :--- | :--- | :--- |
| **D0** | GPIO16 | LED 1 | Queue count — Bit 0 (LSB) |
| **D1** | GPIO5 | LED 2 | Queue count — Bit 1 |
| **D2** | GPIO4 | LED 3 | Queue count — Bit 2 (MSB) |
| **D3** | GPIO0 | LED 4 | Queue FULL indicator |
| **D4** | GPIO2 | Button 1 | Enqueue 2 s task |
| **D5** | GPIO14 | Button 2 | Enqueue 3 s task |
| **D6** | GPIO12 | Button 3 | Enqueue 5 s task |
| **D7** | GPIO13 | Button 4 | High-priority flush (empties queue) |

* **LEDs (`D0`–`D3`):** Connect each pin through a `220 Ω`–`330 Ω` resistor to the LED anode (long leg), and connect the cathode (short leg) to `GND`.
* **Buttons (`D4`–`D7`):** Connect one side of each push button to its GPIO pin and the other side directly to `GND` (internal pull-ups are enabled in software).

---

## Linux Setup Guide

### 1. Install Prerequisites
Install the required build tools and Python packages on Ubuntu/Debian:
```bash
sudo apt-get update
sudo apt-get install -y gcc git wget make libncurses-dev flex bison gperf python3 python3-pip python3-serial
```

Add your user to the `dialout` group so you can access `/dev/ttyUSB0` without `sudo` (log out and back in for this to take effect):
```bash
sudo usermod -a -G dialout $USER
```

### 2. Clone the SDK & Install the Xtensa Toolchain
```bash
mkdir -p ~/esp && cd ~/esp
git clone --recursive https://github.com/espressif/ESP8266_RTOS_SDK.git
```

Download and extract the Linux 64-bit `xtensa-lx106-elf` toolchain:
```bash
mkdir -p ~/esp/tools && cd ~/esp/tools
wget https://dl.espressif.com/dl/xtensa-lx106-elf-gcc8_4_0-esp-2020r3-linux-amd64.tar.gz
tar -xzf xtensa-lx106-elf-gcc8_4_0-esp-2020r3-linux-amd64.tar.gz
```

### 3. Configure Environment Variables & Python Dependencies
Add `IDF_PATH` and the toolchain `bin` directory to `~/.bashrc`, then reload it:
```bash
echo 'export IDF_PATH="$HOME/esp/ESP8266_RTOS_SDK"' >> ~/.bashrc
echo 'export PATH="$HOME/esp/tools/xtensa-lx106-elf/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

Install the SDK's Python requirements:
```bash
python3 -m pip install --user -r $IDF_PATH/requirements.txt
```

Verify the compiler is available:
```bash
xtensa-lx106-elf-gcc --version
```

### 4. Set Up the Project
Copy the `hello_world` template into your workspace and replace its main source file with this project's C code:
```bash
cp -r $IDF_PATH/examples/get-started/hello_world ~/esp/nodemcu_queue_demo
cd ~/esp/nodemcu_queue_demo
```
Replace the contents of `main/hello_world_main.c` with the project source code.

### 5. Configure Serial Port & Flash Size
Plug in the NodeMCU via USB and check its serial port (typically `/dev/ttyUSB0`):
```bash
ls /dev/ttyUSB*
```

Ensure your terminal is at least 80×19 characters, then run:
```bash
make menuconfig
```
1. Navigate to **Serial flasher config → Default serial port** and set it to `/dev/ttyUSB0` (or your detected port).
2. Set **Flash size** to **4 MB**.
3. Select **Save**, then **Exit**.

### 6. Build, Flash, and Monitor
From `~/esp/nodemcu_queue_demo`, run:
```bash
make flash monitor
```
*(Press `Ctrl + ]` to exit the serial monitor. To wipe the flash later, run `make erase_flash`.)*

---

## How to Test on ESP8266

1. **Verify Startup:** After flashing completes, the serial monitor prints `NodeMCU queue system starting` and all four LEDs (`D0`–`D3`) remain OFF. (If the monitor stays blank, press the onboard **RST** button once while ensuring `D4` is not pressed.)
2. **Single Task Execution:** Press **D4** (2 s), **D5** (3 s), or **D6** (5 s) once. The monitor logs the task being added and started, and **D0** lights up (binary `001`). Once the duration elapses, `Task finished, 0 left` prints and **D0** turns OFF.
3. **Queueing & Full Indicator:** Press **D6** (5 s) 7 times rapidly, then press it an 8th time. LEDs `D0`–`D2` count up in binary (`001` to `111`). On the 7th press, **D3** (Queue FULL) turns ON. On the 8th press, the monitor prints `[5 sec task] queue FULL, task rejected`.
4. **High-Priority Flush:** Queue 3 or 4 tasks with **D6**, then press **D7** while the LEDs are lit. The monitor prints `[HIGH PRIORITY] queue emptied` followed by `Task aborted by high priority`, and all four LEDs (`D0`–`D3`) turn OFF immediately.