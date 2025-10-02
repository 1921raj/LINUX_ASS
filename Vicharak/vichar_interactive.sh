#!/bin/bash
# Fully fixed interactive script for Vicharak dynamic circular queue

DRIVER_DIR=~/Desktop/Vicharak_driver
USER_DIR=~/Desktop/Vicharak_user
DEVICE=/dev/vicharak

echo "=== Step 1: Build kernel module ==="
cd "$DRIVER_DIR" || exit
make clean
make || { echo "Kernel module build failed!"; exit 1; }

echo "=== Step 2: Remove old module and insert new one ==="
sudo rmmod vicharak_driver 2>/dev/null
sudo insmod vicharak_driver.ko
sleep 1

# Get major number from dmesg or default to 240
MAJOR_NUM=$(dmesg | tail -n 20 | grep -oP 'major (\d+)' | tail -1)
MAJOR_NUM=${MAJOR_NUM:-240}

# Create device node if not exists and set permissions
if [ ! -e "$DEVICE" ]; then
    echo "=== Step 3: Creating device node ==="
    sudo mknod "$DEVICE" c "$MAJOR_NUM" 0
fi
sudo chmod 666 "$DEVICE"
sleep 1  # ensure module is ready

echo "=== Step 4: Build user-space programs ==="
cd "$USER_DIR" || exit
make || { echo "User-space build failed!"; exit 1; }

echo "=== Step 5: Configure queue size ==="
./configurator || { echo "Failed to configure queue"; exit 1; }

# Interactive loop
while true; do
    echo
    echo "Choose action:"
    echo "1) Push data"
    echo "2) Pop data"
    echo "3) Exit"
    read -rp "Enter choice [1-3]: " choice

    case $choice in
        1)
            ./filler_blocking || echo "Failed to push data"
            ;;
        2)
            ./reader || echo "Failed to pop data"
            ;;
        3)
            echo "Exiting..."
            break
            ;;
        *)
            echo "Invalid choice, try again."
            ;;
    esac
done

echo "=== Cleanup ==="
sudo rmmod vicharak_driver
sudo rm -f "$DEVICE"
echo "Module removed and device cleaned up."
