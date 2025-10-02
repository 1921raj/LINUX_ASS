Vicharak Dynamic Circular Queue Driver
=====================================

This project implements a Linux character device driver (vicharak_driver)
that provides a dynamic circular queue. It also includes user-space programs
(configurator, reader, filler_blocking) to interact with the driver.

Project Structure
-----------------
Vicharak_driver/   → Kernel module source and Makefile
Vicharak_user/     → User-space programs (configurator, reader, filler_blocking) and Makefile

Features
--------
- Dynamic circular queue with configurable size via IOCTL.
- Blocking operations for push/pop.
- Kernel module with auto-created /dev/vicharak.
- User-space utilities:
  - configurator → Set queue size.
  - reader → Pop data from queue.
  - filler_blocking → Push data into queue.

Prerequisites
-------------
- Linux system (tested on Kali GNU/Linux 2025.2)
- Kernel headers installed:
  sudo apt install build-essential linux-headers-$(uname -r)
- Root privileges for module insertion.

Build & Run
-----------

1. Build and insert the driver:
   cd ~/Desktop/Vicharak_driver
   make
   sudo insmod vicharak_driver.ko

   Verify:
   lsmod | grep vicharak
   dmesg | tail

2. Create /dev/vicharak automatically:
   sudo nano /etc/udev/rules.d/99-vicharak.rules
   Add:
     KERNEL=="vicharak", NAME="vicharak", MODE="0666"

   Reload udev rules and reinsert module:
   sudo udevadm control --reload-rules
   sudo udevadm trigger
   sudo rmmod vicharak_driver
   sudo insmod vicharak_driver.ko

   Check:
   ls -l /dev/vicharak
   Expected:
   crw-rw-rw- 1 root root 244, 0 Oct  2 12:34 /dev/vicharak

3. Build user programs:
   cd ~/Desktop/Vicharak_user
   make

4. Run user programs:
   - Set queue size:
     ./configurator
     Example output: queue sized to 4096 bytes

   - Push data:
     ./filler_blocking
     Example output:
       PUSHing 14 bytes (this may block if buffer full)...
       pushed successfully

   - Pop data:
     ./reader
     Example output:
       popped (14 bytes): hello-blocking

Cleanup
-------
Remove the driver and device:
   sudo rmmod vicharak_driver

Notes
-----
- Always check dmesg logs for driver messages.
- If "open: No such device or address" appears, ensure /dev/vicharak exists and driver is inserted.
- Permissions are handled automatically via udev rule.

License
-------
For educational and research use. Modify as needed.
