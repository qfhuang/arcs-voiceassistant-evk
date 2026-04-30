#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
USB CDC Image Receiver Tool
Receives images from device via USB CDC and saves them as BMP files.
"""

import serial
import serial.tools.list_ports
import struct
import os
import sys
import time
import json
from datetime import datetime
import tkinter as tk
from tkinter import ttk, messagebox, scrolledtext, filedialog
import threading
import queue
from PIL import Image, ImageTk
import io

# Protocol constants (matching C header)
IMG_USB_MAGIC = 0x494D4743  # "IMGC"

# Command constants (matching img_stream_usb.h)
IMG_USB_CMD_SET_MODE = 0xA1        # Set scan mode (followed by 1 byte mode parameter)
IMG_USB_CMD_SET_BRIGHTNESS = 0xA2  # Set image brightness (followed by 1 byte: 0-100)
IMG_USB_CMD_ADJUST_COORD = 0xA3    # Adjust image coordinates (followed by 1 byte direction)
IMG_USB_CMD_GET_COORD = 0xA4       # Get current coordinates
IMG_USB_CMD_SET_COORD = 0xA5       # Set absolute coordinates (4 bytes: X_low, X_high, Y_low, Y_high)
IMG_USB_CMD_SAVE_PARAMS = 0xA6     # Save parameters to flash (no parameters)
IMG_USB_CMD_GET_BRIGHTNESS = 0xA7  # Get current brightness

# Response constants
IMG_USB_RESP_COORD = 0xC1          # Coordinate response (5 bytes: 0xC1 + X_low, X_high, Y_low, Y_high)
IMG_USB_RESP_SAVE_RESULT = 0xC2    # Save result response (2 bytes: 0xC2 + result)
IMG_USB_RESP_BRIGHTNESS = 0xC3     # Brightness response (2 bytes: 0xC3 + brightness)

# Save result codes
IMG_USB_SAVE_SUCCESS = 0x00
IMG_USB_SAVE_FAIL = 0x01

# Scan mode constants
SCAN_MODE_SINGLELINE = 0  # Single line mode (exits calibration)
SCAN_MODE_MULTILINE = 1   # Multi line mode (exits calibration)
SCAN_MODE_DEBUG = 4       # Debug mode (enters calibration)
SCAN_MODE_ADJUST = 6      # Adjust mode (enters calibration)

# Coordinate adjustment directions
IMG_USB_COORD_Y_UP = 0x00
IMG_USB_COORD_Y_DOWN = 0x01
IMG_USB_COORD_X_LEFT = 0x02
IMG_USB_COORD_X_RIGHT = 0x03

# Packet header format: <I I (little-endian)
# magic (4 bytes), size (4 bytes)
PACKET_HEADER_FORMAT = '<II'
PACKET_HEADER_SIZE = struct.calcsize(PACKET_HEADER_FORMAT)


def get_script_dir():
    """Get the directory where this script is located"""
    return os.path.dirname(os.path.abspath(__file__))


def get_config_file_path():
    """Get the path to the configuration file"""
    script_dir = get_script_dir()
    return os.path.join(script_dir, '.usb_receiver_config.json')


def load_config():
    """Load configuration from file"""
    config_file = get_config_file_path()
    default_config = {
        'output_dir': os.path.join(get_script_dir(), 'captured_images'),
        'save_images': True
    }

    try:
        if os.path.exists(config_file):
            with open(config_file, 'r', encoding='utf-8') as f:
                config = json.load(f)
                # Merge with defaults to ensure all keys exist
                return {**default_config, **config}
    except Exception as e:
        print(f"Failed to load config: {e}")

    return default_config


def save_config(config):
    """Save configuration to file"""
    config_file = get_config_file_path()
    try:
        with open(config_file, 'w', encoding='utf-8') as f:
            json.dump(config, f, indent=2, ensure_ascii=False)
        return True
    except Exception as e:
        print(f"Failed to save config: {e}")
        return False


class BmpParser:
    """Helper class to parse BMP file info"""

    @staticmethod
    def parse_bmp_info(bmp_data):
        """
        Parse BMP file to extract image information

        Args:
            bmp_data: BMP file data (bytes)

        Returns:
            dict with width, height, type info, or None if invalid
        """
        if len(bmp_data) < 54:  # Minimum BMP header size
            return None

        # Check BMP signature
        signature = struct.unpack('<H', bmp_data[0:2])[0]
        if signature != 0x4D42:  # "BM"
            return None

        # Parse DIB header to get dimensions
        width = struct.unpack('<i', bmp_data[18:22])[0]
        height = struct.unpack('<i', bmp_data[22:26])[0]

        return {
            'width': width,
            'height': abs(height),  # Height can be negative for top-down
            'size': len(bmp_data)
        }


class ImageReceiver:
    """Main image receiver class"""

    def __init__(self, port, baudrate=3000000, output_dir='captured_images', image_queue=None, coord_queue=None, save_result_queue=None, brightness_queue=None, disconnect_queue=None, save_images_callback=None):
        self.port = port
        self.baudrate = baudrate
        self.output_dir = output_dir
        self.serial = None
        self.running = False
        self.calib_mode = False
        self.image_counter = 0
        self.raw_image_counter = 0
        self.image_queue = image_queue  # Queue for sending images to GUI
        self.coord_queue = coord_queue  # Queue for sending coordinate responses to GUI
        self.save_result_queue = save_result_queue  # Queue for sending save result responses to GUI
        self.brightness_queue = brightness_queue  # Queue for sending brightness responses to GUI
        self.disconnect_queue = disconnect_queue  # Queue for sending disconnect notifications to GUI
        self.save_images_callback = save_images_callback  # Callback to check if should save images

        # Create output directory
        os.makedirs(output_dir, exist_ok=True)

        # Create session directory
        session_name = datetime.now().strftime('%Y%m%d_%H%M%S')
        self.session_dir = os.path.join(output_dir, session_name)
        os.makedirs(self.session_dir, exist_ok=True)

    def connect(self):
        """Connect to serial port"""
        try:
            self.serial = serial.Serial(
                port=self.port,
                baudrate=self.baudrate,
                timeout=1
            )
            print(f"Connected to {self.port} at {self.baudrate} baud")
            return True
        except Exception as e:
            print(f"Failed to connect: {e}")
            return False

    def disconnect(self):
        """Disconnect from serial port"""
        if self.serial and self.serial.is_open:
            self.serial.close()
            print("Disconnected")

    def send_binary_command(self, cmd_bytes):
        """Send binary command to device"""
        if self.serial and self.serial.is_open:
            self.serial.write(cmd_bytes)
            self.serial.flush()
            print(f"Sent command: {' '.join(f'0x{b:02X}' for b in cmd_bytes)}")

    def set_scan_mode(self, mode):
        """Set scan mode
        Args:
            mode: Scan mode value
                0 = single line (exits calibration)
                1 = multi line (exits calibration)
                4 = debug mode (enters calibration)
                6 = adjust mode (enters calibration)
        """
        cmd = bytes([IMG_USB_CMD_SET_MODE, mode])
        self.send_binary_command(cmd)

        # Update calibration mode state
        if mode in (SCAN_MODE_SINGLELINE, SCAN_MODE_MULTILINE):
            self.calib_mode = False
            print(f"Set scan mode to {mode} - calibration OFF (sent 0xA1 0x{mode:02X})")
        else:
            self.calib_mode = True
            print(f"Set scan mode to {mode} - calibration ON (sent 0xA1 0x{mode:02X})")

    def start_debug_mode(self):
        """Start debug mode - device will send images"""
        self.set_scan_mode(SCAN_MODE_ADJUST)  # Mode 6 enters calibration
        print("Debug mode started (adjust mode 6)")

    def stop_debug_mode(self):
        """Stop debug mode - device will stop sending images"""
        self.set_scan_mode(SCAN_MODE_SINGLELINE)  # Mode 0 exits calibration
        print("Debug mode stopped (single line mode 0)")

    def set_brightness(self, brightness):
        """Set image brightness
        Args:
            brightness: Brightness value (0-100)
        """
        # Clamp to valid range
        brightness = max(0, min(100, brightness))
        cmd = bytes([IMG_USB_CMD_SET_BRIGHTNESS, brightness])
        self.send_binary_command(cmd)
        print(f"Set brightness to {brightness}% (sent 0xA2 0x{brightness:02X})")

    def adjust_coordinate(self, direction):
        """Adjust image coordinates
        Args:
            direction: Direction constant (Y_UP, Y_DOWN, X_LEFT, X_RIGHT)
        """
        cmd = bytes([IMG_USB_CMD_ADJUST_COORD, direction])
        self.send_binary_command(cmd)

        direction_names = {
            IMG_USB_COORD_Y_UP: "Y UP",
            IMG_USB_COORD_Y_DOWN: "Y DOWN",
            IMG_USB_COORD_X_LEFT: "X LEFT",
            IMG_USB_COORD_X_RIGHT: "X RIGHT"
        }
        dir_name = direction_names.get(direction, f"0x{direction:02X}")
        print(f"Adjust coordinate: {dir_name} (sent 0xA3 0x{direction:02X})")

    def get_coordinates(self):
        """Request current coordinates from device"""
        cmd = bytes([IMG_USB_CMD_GET_COORD])
        self.send_binary_command(cmd)
        print("Get coordinates (sent 0xA4)")

    def get_brightness(self):
        """Request current brightness from device"""
        cmd = bytes([IMG_USB_CMD_GET_BRIGHTNESS])
        self.send_binary_command(cmd)
        print("Get brightness (sent 0xA7)")

    def set_coordinates(self, x, y):
        """Set absolute coordinates
        Args:
            x: X coordinate (-32768 to 32767)
            y: Y coordinate (-32768 to 32767)
        """
        # Pack as signed 16-bit little-endian
        x_low = x & 0xFF
        x_high = (x >> 8) & 0xFF
        y_low = y & 0xFF
        y_high = (y >> 8) & 0xFF

        cmd = bytes([IMG_USB_CMD_SET_COORD, x_low, x_high, y_low, y_high])
        self.send_binary_command(cmd)
        print(f"Set coordinates: X={x}, Y={y} (sent 0xA5 0x{x_low:02X} 0x{x_high:02X} 0x{y_low:02X} 0x{y_high:02X})")

    def save_parameters(self):
        """Request device to save current parameters to flash"""
        cmd = bytes([IMG_USB_CMD_SAVE_PARAMS])
        self.send_binary_command(cmd)
        print("Save parameters request sent (sent 0xA6)")

    def parse_coord_response(self, data):
        """Parse coordinate response from device
        Args:
            data: Response data (should be 5 bytes)
        Returns:
            Tuple (x, y) or None if invalid
        """
        if len(data) >= 5 and data[0] == IMG_USB_RESP_COORD:
            x = struct.unpack('<h', bytes([data[1], data[2]]))[0]  # signed 16-bit little-endian
            y = struct.unpack('<h', bytes([data[3], data[4]]))[0]
            print(f"Received coord response: X={x}, Y={y}")
            return (x, y)
        return None

    def parse_save_result_response(self, data):
        """Parse save result response from device
        Args:
            data: Response data (should be 2 bytes)
        Returns:
            Result code (IMG_USB_SAVE_SUCCESS or IMG_USB_SAVE_FAIL) or None if invalid
        """
        if len(data) >= 2 and data[0] == IMG_USB_RESP_SAVE_RESULT:
            result = data[1]
            result_str = "SUCCESS" if result == IMG_USB_SAVE_SUCCESS else "FAIL"
            print(f"Received save result response: {result_str} (0x{result:02X})")
            return result
        return None

    def parse_brightness_response(self, data):
        """Parse brightness response from device
        Args:
            data: Response data (should be 2 bytes)
        Returns:
            Brightness value (0-100) or None if invalid
        """
        if len(data) >= 2 and data[0] == IMG_USB_RESP_BRIGHTNESS:
            brightness = data[1]
            print(f"Received brightness response: {brightness}%")
            return brightness
        return None

    def receive_packet_header(self):
        """Receive and parse packet header with magic sync"""
        max_sync_attempts = 1000  # Maximum bytes to search for magic
        sync_buffer = bytearray()

        # Try to find magic number by reading byte-by-byte
        for attempt in range(max_sync_attempts):
            byte = self.serial.read(1)
            if not byte:
                return None

            sync_buffer.append(byte[0])

            # Keep buffer at magic size (4 bytes)
            if len(sync_buffer) > 4:
                sync_buffer.pop(0)

            # Check if we found the magic number
            if len(sync_buffer) == 4:
                magic = struct.unpack('<I', bytes(sync_buffer))[0]
                if magic == IMG_USB_MAGIC:
                    # Found magic! Now read the size field
                    size_data = self.serial.read(4)
                    if len(size_data) < 4:
                        print("Failed to read size field after finding magic")
                        return None

                    size = struct.unpack('<I', size_data)[0]

                    # Validate size is reasonable (< 100MB)
                    if size > 100 * 1024 * 1024:
                        print(f"Invalid size: {size} bytes (too large)")
                        sync_buffer.clear()
                        continue

                    if attempt > 0:
                        print(f"Magic found after skipping {attempt} bytes")

                    return {
                        'size': size
                    }

        print(f"Failed to find magic number after searching {max_sync_attempts} bytes")
        return None

    def receive_bmp_data(self, size):
        """Receive BMP file data with timeout handling"""
        data = bytearray()
        remaining = size
        timeout_count = 0
        max_timeout = 10  # Maximum number of consecutive timeouts

        while remaining > 0:
            chunk_size = min(remaining, 4096)
            chunk = self.serial.read(chunk_size)

            if not chunk:
                # No data received
                timeout_count += 1
                if timeout_count >= max_timeout:
                    print(f"Timeout receiving BMP data after {len(data)}/{size} bytes")
                    break
                time.sleep(0.01)  # Wait a bit before retry
                continue

            # Data received, reset timeout counter
            timeout_count = 0
            data.extend(chunk)
            remaining -= len(chunk)

            # Print progress for large images
            if size > 10000 and len(data) % 10000 < chunk_size:
                print(f"Progress: {len(data)}/{size} bytes ({100*len(data)//size}%)")

        if len(data) != size:
            percent = 100*len(data)//size if size > 0 else 0
            print(f"ERROR: Incomplete BMP data - expected {size} bytes, got {len(data)} bytes ({percent}%)")
            print(f"  This usually indicates device send failure or slow USB connection")
            # Return None for incomplete data to avoid corrupted images
            return None

        return bytes(data)

    def save_bmp_image(self, bmp_data):
        """Save BMP image to file and send to GUI"""
        # Parse BMP to get info
        info = BmpParser.parse_bmp_info(bmp_data)
        if not info:
            print("ERROR: Failed to parse BMP data - invalid BMP format")
            return None

        width = info['width']
        height = info['height']

        # Additional validation: check if data size matches BMP file size field
        if len(bmp_data) < 54:
            print(f"ERROR: BMP data too small: {len(bmp_data)} bytes")
            return None

        # Read BMP file size from header (bytes 2-5)
        bmp_file_size = struct.unpack('<I', bmp_data[2:6])[0]
        if bmp_file_size != len(bmp_data):
            print(f"WARNING: BMP file size mismatch - header says {bmp_file_size} bytes, got {len(bmp_data)} bytes")
            # This might indicate incomplete data, but we'll try to process it anyway
            # Some BMP generators don't set this field correctly

        # Calculate expected data size for 8-bit grayscale BMP
        # Each row is padded to 4-byte boundary
        row_size = ((width + 3) // 4) * 4  # Round up to multiple of 4
        expected_pixel_data_size = row_size * height
        expected_total_size = 54 + 1024 + expected_pixel_data_size  # Header + Palette + Pixels

        if len(bmp_data) < expected_total_size:
            print(f"ERROR: Incomplete BMP data - expected at least {expected_total_size} bytes for {width}x{height} image, got {len(bmp_data)} bytes")
            print(f"  This will result in incomplete/corrupted image display")
            # Return None to reject incomplete images
            return None

        # Generate filename based on counter
        timestamp = datetime.now().strftime('%H%M%S')
        filename = f'image_{self.image_counter:04d}_{timestamp}_{width}x{height}.bmp'

        # Check if should save to disk
        should_save = True
        if self.save_images_callback is not None:
            should_save = self.save_images_callback()

        # Save BMP file to disk only if enabled
        if should_save:
            filepath = os.path.join(self.session_dir, filename)
            with open(filepath, 'wb') as f:
                f.write(bmp_data)
            print(f"Saved image #{self.image_counter + 1}: {filename} ({width}x{height})")
        else:
            print(f"Received image #{self.image_counter + 1}: {filename} ({width}x{height}) - not saved to disk")

        self.image_counter += 1

        # Send image to GUI for display
        if self.image_queue is not None:
            try:
                # Load image using PIL
                image = Image.open(io.BytesIO(bmp_data))
                self.image_queue.put(('image', image, filename))
            except Exception as e:
                print(f"Failed to load image for display: {e}")

        return filename

    def receive_loop(self, message_callback=None):
        """Main receive loop"""
        self.running = True

        while self.running:
            try:
                # Check if serial port is still open
                if not self.serial or not self.serial.is_open:
                    print("Serial port closed, exiting receive loop")
                    break

                # Check if data is available
                if self.serial.in_waiting > 0:
                    # Peek at first byte to check if it's a coordinate response
                    first_byte = self.serial.read(1)
                    if not first_byte:
                        # No data available despite in_waiting > 0
                        # This can happen with device disconnection or buffer issues
                        time.sleep(0.05)
                        continue

                    if first_byte[0] == IMG_USB_RESP_COORD:
                        # This is a coordinate response - read remaining 4 bytes
                        remaining = self.serial.read(4)
                        if len(remaining) == 4:
                            # Parse coordinate response
                            response_data = first_byte + remaining
                            coords = self.parse_coord_response(response_data)
                            if coords and self.coord_queue:
                                self.coord_queue.put(coords)
                        else:
                            print(f"Incomplete coordinate response received: {len(remaining)} bytes")
                    elif first_byte[0] == IMG_USB_RESP_SAVE_RESULT:
                        # This is a save result response - read remaining 1 byte
                        remaining = self.serial.read(1)
                        if len(remaining) == 1:
                            # Parse save result response
                            response_data = first_byte + remaining
                            result = self.parse_save_result_response(response_data)
                            if result is not None and self.save_result_queue:
                                self.save_result_queue.put(result)
                        else:
                            print(f"Incomplete save result response received: {len(remaining)} bytes")
                    elif first_byte[0] == IMG_USB_RESP_BRIGHTNESS:
                        # This is a brightness response - read remaining 1 byte
                        remaining = self.serial.read(1)
                        if len(remaining) == 1:
                            # Parse brightness response
                            response_data = first_byte + remaining
                            brightness = self.parse_brightness_response(response_data)
                            if brightness is not None and self.brightness_queue:
                                self.brightness_queue.put(brightness)
                        else:
                            print(f"Incomplete brightness response received: {len(remaining)} bytes")
                    else:
                        # Not a coordinate response, might be part of image packet
                        # Put the byte back by searching for magic number
                        # Create a buffer starting with this byte
                        sync_buffer = bytearray([first_byte[0]])

                        # Try to find magic number
                        max_sync_attempts = 1000
                        magic_found = False

                        for attempt in range(max_sync_attempts):
                            # Check if still running and port is open
                            if not self.running or not self.serial.is_open:
                                break

                            # Check if we have magic
                            if len(sync_buffer) == 4:
                                magic = struct.unpack('<I', bytes(sync_buffer))[0]
                                if magic == IMG_USB_MAGIC:
                                    magic_found = True
                                    break

                            # Read next byte
                            if len(sync_buffer) < 4:
                                byte = self.serial.read(1)
                                if not byte:
                                    break
                                sync_buffer.append(byte[0])
                            else:
                                # Shift buffer and read new byte
                                sync_buffer.pop(0)
                                byte = self.serial.read(1)
                                if not byte:
                                    break
                                sync_buffer.append(byte[0])

                        if magic_found and self.running and self.serial.is_open:
                            # Found magic! Now read the size field
                            size_data = self.serial.read(4)
                            if len(size_data) == 4:
                                size = struct.unpack('<I', size_data)[0]

                                # Validate size is reasonable (< 100MB)
                                if size > 0 and size < 100 * 1024 * 1024:
                                    msg = f"Receiving BMP image: size={size} bytes"
                                    print(msg)
                                    if message_callback:
                                        message_callback(msg)

                                    bmp_data = self.receive_bmp_data(size)

                                    if bmp_data:
                                        filename = self.save_bmp_image(bmp_data)

                                        if filename:
                                            msg = f"Saved: {filename}"
                                            print(msg)
                                            if message_callback:
                                                message_callback(msg)
                else:
                    time.sleep(0.01)

            except serial.SerialException as e:
                # Serial port error - likely disconnected
                print(f"Serial port error: {e}")
                if message_callback:
                    message_callback(f"Serial error: {e}")
                self.disconnect()  # Disconnect serial port
                # Notify GUI to update disconnect status
                if self.disconnect_queue:
                    self.disconnect_queue.put(f"Serial error: {e}")
                break  # Exit loop on serial errors
            except Exception as e:
                print(f"Error in receive loop: {e}")
                if message_callback:
                    message_callback(f"Error: {e}")
                self.disconnect()  # Disconnect serial port
                # Notify GUI to update disconnect status
                if self.disconnect_queue:
                    self.disconnect_queue.put(f"Error: {e}")
                break  # Exit loop on error

    def stop(self):
        """Stop receive loop"""
        self.running = False


class ImageReceiverGUI:
    """GUI for Image Receiver"""

    def __init__(self, root):
        self.root = root
        self.root.title("USB Image Receiver")
        self.root.geometry("1200x700")

        self.receiver = None
        self.receive_thread = None
        self.message_queue = queue.Queue()
        self.image_queue = queue.Queue()  # Queue for image display
        self.coord_queue = queue.Queue()  # Queue for coordinate responses
        self.save_result_queue = queue.Queue()  # Queue for save result responses
        self.brightness_queue = queue.Queue()  # Queue for brightness responses
        self.disconnect_queue = queue.Queue()  # Queue for disconnect notifications
        self.current_photo = None  # Keep reference to prevent garbage collection

        # Load configuration from file
        self.config = load_config()
        self.output_dir = self.config.get('output_dir', os.path.join(get_script_dir(), 'captured_images'))
        self.save_images = self.config.get('save_images', True)

        self.save_timeout_timer = None  # Timer for save operation timeout
        self.debug_mode_timeout_timer = None  # Timer for debug mode entry timeout
        self.brightness_debounce_timer = None  # Timer for brightness slider debounce
        self.waiting_for_debug_mode_coord = False  # Flag for waiting for initial coordinates
        self.waiting_for_debug_mode_brightness = False  # Flag for waiting for initial brightness

        self.create_widgets()
        self.update_message_display()
        self.update_image_display()
        self.update_coord_display_from_queue()
        self.update_save_result_from_queue()
        self.update_brightness_display_from_queue()
        self.update_disconnect_status_from_queue()

    def create_widgets(self):
        """Create GUI widgets"""

        # Main container with two columns
        main_container = ttk.Frame(self.root)
        main_container.pack(fill=tk.BOTH, expand=True, padx=5, pady=5)

        # Left column for controls
        left_frame = ttk.Frame(main_container)
        left_frame.pack(side=tk.LEFT, fill=tk.BOTH, expand=False, padx=(0, 5))

        # Right column for image display and messages
        right_frame = ttk.Frame(main_container)
        right_frame.pack(side=tk.RIGHT, fill=tk.BOTH, expand=True, padx=(5, 0))

        # Connection frame (left column)
        conn_frame = ttk.LabelFrame(left_frame, text="Connection", padding=10)
        conn_frame.pack(fill=tk.X, pady=5)

        ttk.Label(conn_frame, text="Port:").grid(row=0, column=0, sticky=tk.W)
        self.port_combo = ttk.Combobox(conn_frame, width=20, state="readonly")
        self.port_combo.grid(row=0, column=1, padx=5)
        self.refresh_ports()

        ttk.Button(conn_frame, text="Refresh", command=self.refresh_ports).grid(row=0, column=2, padx=5)

        # Combined connect/disconnect button
        self.connect_btn = ttk.Button(conn_frame, text="Connect", command=self.toggle_connection)
        self.connect_btn.grid(row=0, column=3, padx=5)

        # Control frame (left column)
        ctrl_frame = ttk.LabelFrame(left_frame, text="Control", padding=10)
        ctrl_frame.pack(fill=tk.X, pady=5)

        self.debug_btn = ttk.Button(ctrl_frame, text="Start Debug",
                                    command=self.toggle_debug_mode, state=tk.DISABLED)
        self.debug_btn.pack(side=tk.LEFT, padx=5)

        self.status_label = ttk.Label(ctrl_frame, text="Status: Disconnected", foreground="red")
        self.status_label.pack(side=tk.LEFT, padx=20)

        # Brightness adjustment frame (left column)
        brightness_frame = ttk.LabelFrame(left_frame, text="Brightness Adjustment", padding=10)
        brightness_frame.pack(fill=tk.X, pady=5)

        ttk.Label(brightness_frame, text="Brightness:").pack(side=tk.LEFT, padx=5)

        self.brightness_var = tk.IntVar(value=50)
        self.brightness_scale = ttk.Scale(brightness_frame, from_=0, to=100,
                                         orient=tk.HORIZONTAL, variable=self.brightness_var,
                                         command=self.on_brightness_changed, state=tk.DISABLED)
        self.brightness_scale.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=5)

        self.brightness_label = ttk.Label(brightness_frame, text="50%", width=5)
        self.brightness_label.pack(side=tk.LEFT, padx=5)

        # Coordinate adjustment frame (left column)
        coord_frame = ttk.LabelFrame(left_frame, text="Coordinate Adjustment", padding=10)
        coord_frame.pack(fill=tk.X, pady=5)

        # Main container for coordinate controls - center aligned
        coord_container = ttk.Frame(coord_frame)
        coord_container.pack(expand=True)

        # Coordinate input and read/set buttons (top row)
        coord_input_frame = ttk.Frame(coord_container)
        coord_input_frame.pack(pady=(0, 10))

        ttk.Label(coord_input_frame, text="X:").grid(row=0, column=0, padx=5, sticky=tk.E)
        self.x_coord_var = tk.StringVar(value="0")
        self.x_coord_entry = ttk.Entry(coord_input_frame, textvariable=self.x_coord_var, width=8, state=tk.DISABLED)
        self.x_coord_entry.grid(row=0, column=1, padx=5)

        ttk.Label(coord_input_frame, text="Y:").grid(row=0, column=2, padx=5, sticky=tk.E)
        self.y_coord_var = tk.StringVar(value="0")
        self.y_coord_entry = ttk.Entry(coord_input_frame, textvariable=self.y_coord_var, width=8, state=tk.DISABLED)
        self.y_coord_entry.grid(row=0, column=3, padx=5)

        self.btn_get_coord = ttk.Button(coord_input_frame, text="Read", command=self.read_coordinates, state=tk.DISABLED, width=6)
        self.btn_get_coord.grid(row=0, column=4, padx=5)

        self.btn_set_coord = ttk.Button(coord_input_frame, text="Set", command=self.set_coordinates, state=tk.DISABLED, width=6)
        self.btn_set_coord.grid(row=0, column=5, padx=5)

        # Coordinate adjustment buttons grid (bottom row)
        coord_grid = ttk.Frame(coord_container)
        coord_grid.pack()

        # Up button
        self.btn_up = ttk.Button(coord_grid, text="↑", width=5,
                                command=lambda: self.adjust_coord(IMG_USB_COORD_Y_UP),
                                state=tk.DISABLED)
        self.btn_up.grid(row=0, column=1, padx=2, pady=2)

        # Left, Center, Right buttons
        self.btn_left = ttk.Button(coord_grid, text="←", width=5,
                                   command=lambda: self.adjust_coord(IMG_USB_COORD_X_LEFT),
                                   state=tk.DISABLED)
        self.btn_left.grid(row=1, column=0, padx=2, pady=2)

        ttk.Label(coord_grid, text="•", font=('Arial', 12)).grid(row=1, column=1)  # Center marker

        self.btn_right = ttk.Button(coord_grid, text="→", width=5,
                                    command=lambda: self.adjust_coord(IMG_USB_COORD_X_RIGHT),
                                    state=tk.DISABLED)
        self.btn_right.grid(row=1, column=2, padx=2, pady=2)

        # Down button
        self.btn_down = ttk.Button(coord_grid, text="↓", width=5,
                                   command=lambda: self.adjust_coord(IMG_USB_COORD_Y_DOWN),
                                   state=tk.DISABLED)
        self.btn_down.grid(row=2, column=1, padx=2, pady=2)

        # Save parameters button (at bottom of coordinate adjustment frame)
        save_button_frame = ttk.Frame(coord_container)
        save_button_frame.pack(pady=(10, 0))

        self.btn_save_params = ttk.Button(save_button_frame, text="Save Parameters",
                                          command=self.save_parameters, state=tk.DISABLED,
                                          width=20)
        self.btn_save_params.pack()

        # Spacer to push output directory to bottom
        spacer_frame = ttk.Frame(left_frame)
        spacer_frame.pack(fill=tk.BOTH, expand=True)

        # Output directory frame (left column - bottom)
        dir_frame = ttk.LabelFrame(left_frame, text="Output Directory", padding=10)
        dir_frame.pack(fill=tk.X, pady=5, side=tk.BOTTOM)

        # Save images checkbox on the left
        self.save_images_var = tk.BooleanVar(value=self.save_images)
        self.save_images_checkbox = ttk.Checkbutton(
            dir_frame,
            text="Save",
            variable=self.save_images_var,
            command=self.on_save_images_changed
        )
        self.save_images_checkbox.pack(side=tk.LEFT, padx=(0, 5))

        # Update browse button state based on save_images
        if not self.save_images:
            # Will be set after browse_btn is created, so we need to check later
            self.root.after(10, lambda: self.browse_btn.config(state=tk.DISABLED if not self.save_images else tk.NORMAL))

        # Directory path label in the middle
        self.dir_label = ttk.Label(dir_frame, text=self.output_dir, relief=tk.SUNKEN, anchor=tk.W)
        self.dir_label.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=(0, 5))

        # Browse button on the right
        self.browse_btn = ttk.Button(dir_frame, text="Browse...", command=self.browse_directory)
        self.browse_btn.pack(side=tk.RIGHT)

        # Image display frame (right column - top)
        image_frame = ttk.LabelFrame(right_frame, text="Latest Image", padding=10)
        image_frame.pack(fill=tk.BOTH, expand=True, pady=(0, 5))

        # Image canvas
        canvas_frame = ttk.Frame(image_frame)
        canvas_frame.pack(fill=tk.BOTH, expand=True)

        self.image_canvas = tk.Canvas(canvas_frame, bg='gray20', highlightthickness=0)
        self.image_canvas.pack(fill=tk.BOTH, expand=True)

        # Image info label
        self.image_info_label = ttk.Label(image_frame, text="No image received yet")
        self.image_info_label.pack(pady=5)

        # Message frame (right column - bottom)
        msg_frame = ttk.LabelFrame(right_frame, text="Messages", padding=10)
        msg_frame.pack(fill=tk.BOTH, expand=False, pady=(5, 0))

        self.message_text = scrolledtext.ScrolledText(msg_frame, height=10, state=tk.DISABLED)
        self.message_text.pack(fill=tk.BOTH, expand=True)

        # Info frame (right column - bottom)
        info_frame = ttk.Frame(right_frame, padding=5)
        info_frame.pack(fill=tk.X, pady=(5, 0))

        self.info_label = ttk.Label(info_frame, text="Images received: 0")
        self.info_label.pack(side=tk.LEFT)

    def refresh_ports(self):
        """Refresh available serial ports"""
        ports = [port.device for port in serial.tools.list_ports.comports()]
        self.port_combo['values'] = ports
        if ports:
            self.port_combo.current(0)

    def on_save_images_changed(self):
        """Handle save images checkbox change"""
        self.save_images = self.save_images_var.get()

        # Enable/disable browse button based on save option
        if self.save_images:
            self.browse_btn.config(state=tk.NORMAL)
            status = "enabled"
        else:
            self.browse_btn.config(state=tk.DISABLED)
            status = "disabled"

        self.add_message(f"Image saving {status}")

        # Save configuration
        self.config['save_images'] = self.save_images
        save_config(self.config)

    def browse_directory(self):
        """Browse and select output directory"""
        from tkinter import filedialog

        selected_dir = filedialog.askdirectory(
            title="Select Output Directory",
            initialdir=self.output_dir
        )

        if selected_dir:
            self.output_dir = os.path.abspath(selected_dir)
            self.dir_label.config(text=self.output_dir)
            self.add_message(f"Output directory changed to: {self.output_dir}")

            # Save configuration
            self.config['output_dir'] = self.output_dir
            save_config(self.config)

    def on_brightness_changed(self, value):
        """Handle brightness slider change with debounce"""
        brightness = int(float(value))
        self.brightness_label.config(text=f"{brightness}%")

        # Debounce: cancel previous pending send, schedule new one after 200ms
        if self.brightness_debounce_timer:
            self.root.after_cancel(self.brightness_debounce_timer)
        self.brightness_debounce_timer = self.root.after(
            100, self._send_brightness, brightness)

    def _send_brightness(self, brightness):
        """Actually send brightness command to device"""
        self.brightness_debounce_timer = None
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            self.receiver.set_brightness(brightness)

    def read_coordinates(self):
        """Request coordinates from device"""
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            self.receiver.get_coordinates()
            self.add_message("Reading coordinates from device...")

    def set_coordinates(self):
        """Set coordinates to device"""
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            try:
                x = int(self.x_coord_var.get())
                y = int(self.y_coord_var.get())

                # Clamp to valid range for int16_t
                x = max(-32768, min(32767, x))
                y = max(-32768, min(32767, y))

                self.receiver.set_coordinates(x, y)
                self.add_message(f"Setting coordinates: X={x}, Y={y}")
            except ValueError:
                messagebox.showerror("Error", "Invalid coordinate value. Please enter integers.")

    def adjust_coord(self, direction):
        """Handle coordinate adjustment button press"""
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            self.receiver.adjust_coordinate(direction)
            # Device will send response automatically, no need to update UI here

    def update_coord_display(self, x, y):
        """Update coordinate display from device response"""
        self.x_coord_var.set(str(x))
        self.y_coord_var.set(str(y))
        self.add_message(f"Coordinates updated: X={x}, Y={y}")

    def save_parameters(self):
        """Send save parameters command to device"""
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            # Send save command
            self.receiver.save_parameters()
            self.add_message("Saving parameters...")

            # Disable save button while waiting for response
            self.btn_save_params.config(state=tk.DISABLED, text="Saving...")

            # Clear any pending save results from queue
            try:
                while True:
                    self.save_result_queue.get_nowait()
            except queue.Empty:
                pass

            # Start timeout timer (3 seconds)
            if self.save_timeout_timer:
                self.root.after_cancel(self.save_timeout_timer)
            self.save_timeout_timer = self.root.after(3000, self.handle_save_timeout)

    def handle_save_timeout(self):
        """Handle save operation timeout"""
        self.save_timeout_timer = None

        # Check if we already got a response
        if not self.save_result_queue.empty():
            return  # Response arrived, will be handled by update_save_result_from_queue

        # No response received - show timeout message
        messagebox.showwarning("Save Timeout", "Save parameters timeout.\nPlease check device connection.")
        self.add_message("Save parameters timeout!")

        # Re-enable save button
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            self.btn_save_params.config(state=tk.NORMAL, text="Save Parameters")

    def toggle_connection(self):
        """Toggle connection state"""
        if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
            # Currently connected, disconnect
            self.disconnect()
        else:
            # Currently disconnected, connect
            self.connect()

    def connect(self):
        """Connect to device"""
        port = self.port_combo.get()
        if not port:
            messagebox.showerror("Error", "Please select a port")
            return

        # Create receiver with user-specified output directory
        self.receiver = ImageReceiver(port, output_dir=self.output_dir,
                                     image_queue=self.image_queue,
                                     coord_queue=self.coord_queue,
                                     save_result_queue=self.save_result_queue,
                                     brightness_queue=self.brightness_queue,
                                     disconnect_queue=self.disconnect_queue,
                                     save_images_callback=lambda: self.save_images)

        if self.receiver.connect():
            self.add_message(f"Connected to {port}")
            self.add_message(f"Output directory: {self.output_dir}")
            self.add_message(f"Session directory: {self.receiver.session_dir}")
            self.status_label.config(text="Status: Connected", foreground="green")

            # Update connection button
            self.connect_btn.config(text="Disconnect")

            # Disable port selection while connected
            self.port_combo.config(state="disabled")

            # Enable controls
            self.debug_btn.config(state=tk.NORMAL)
            self.brightness_scale.config(state=tk.NORMAL)
            self.btn_up.config(state=tk.NORMAL)
            self.btn_down.config(state=tk.NORMAL)
            self.btn_left.config(state=tk.NORMAL)
            self.btn_right.config(state=tk.NORMAL)
            self.btn_get_coord.config(state=tk.NORMAL)
            self.btn_set_coord.config(state=tk.NORMAL)
            self.btn_save_params.config(state=tk.NORMAL)
            self.x_coord_entry.config(state=tk.NORMAL)
            self.y_coord_entry.config(state=tk.NORMAL)

            # Reset coordinate display
            self.x_coord_var.set("0")
            self.y_coord_var.set("0")

            # Start receive thread
            self.receive_thread = threading.Thread(
                target=self.receiver.receive_loop,
                args=(self.message_queue.put,),
                daemon=True
            )
            self.receive_thread.start()
        else:
            messagebox.showerror("Error", f"Failed to connect to {port}")

    def disconnect(self):
        """Disconnect from device"""
        if self.receiver:
            if self.receiver.calib_mode:
                self.receiver.stop_debug_mode()

            self.receiver.stop()
            self.receiver.disconnect()
            self.add_message("Disconnected")
            self.status_label.config(text="Status: Disconnected", foreground="red")

            # Update connection button
            self.connect_btn.config(text="Connect")

            # Re-enable port selection
            self.port_combo.config(state="readonly")

            # Disable controls
            self.debug_btn.config(state=tk.DISABLED, text="Start Debug")
            self.brightness_scale.config(state=tk.DISABLED)
            self.btn_up.config(state=tk.DISABLED)
            self.btn_down.config(state=tk.DISABLED)
            self.btn_left.config(state=tk.DISABLED)
            self.btn_right.config(state=tk.DISABLED)
            self.btn_get_coord.config(state=tk.DISABLED)
            self.btn_set_coord.config(state=tk.DISABLED)
            self.btn_save_params.config(state=tk.DISABLED)
            self.x_coord_entry.config(state=tk.DISABLED)
            self.y_coord_entry.config(state=tk.DISABLED)

            self.receiver = None

    def toggle_debug_mode(self):
        """Toggle debug mode"""
        if not self.receiver:
            return

        if not self.receiver.calib_mode:
            # Start debug mode
            self.add_message("Entering debug mode...")

            # Clear coordinate and brightness queues
            try:
                while True:
                    self.coord_queue.get_nowait()
            except queue.Empty:
                pass

            try:
                while True:
                    self.brightness_queue.get_nowait()
            except queue.Empty:
                pass

            # Set flags to wait for coordinates and brightness
            self.waiting_for_debug_mode_coord = True
            self.waiting_for_debug_mode_brightness = True

            # Disable debug button while entering
            self.debug_btn.config(state=tk.DISABLED, text="Starting...")

            # Send debug mode command
            self.receiver.start_debug_mode()

            # Request current brightness and coordinates from device
            self.receiver.get_brightness()
            self.add_message("Reading brightness from device...")

            self.receiver.get_coordinates()
            self.add_message("Reading coordinates from device...")

            # Start timeout timer (3 seconds)
            if self.debug_mode_timeout_timer:
                self.root.after_cancel(self.debug_mode_timeout_timer)
            self.debug_mode_timeout_timer = self.root.after(3000, self.handle_debug_mode_timeout)

        else:
            # Stop debug mode
            self.receiver.stop_debug_mode()
            self.debug_btn.config(text="Start Debug")
            self.add_message("Debug mode stopped")

    def handle_debug_mode_timeout(self):
        """Handle debug mode entry timeout"""
        self.debug_mode_timeout_timer = None

        # Check if both responses have been received
        if not self.waiting_for_debug_mode_coord and not self.waiting_for_debug_mode_brightness:
            return  # Already handled successfully

        # Timeout - missing responses
        missing = []
        if self.waiting_for_debug_mode_coord:
            missing.append("coordinates")
        if self.waiting_for_debug_mode_brightness:
            missing.append("brightness")

        # Clear flags
        self.waiting_for_debug_mode_coord = False
        self.waiting_for_debug_mode_brightness = False

        # Exit debug mode
        if self.receiver and self.receiver.calib_mode:
            self.receiver.stop_debug_mode()

        # Re-enable debug button
        self.debug_btn.config(state=tk.NORMAL, text="Start Debug")

        # Show error message
        missing_str = " and ".join(missing)
        messagebox.showerror("Debug Mode Failed",
                           f"Failed to enter debug mode.\nNo response for: {missing_str}.\nPlease check device connection.")
        self.add_message(f"Failed to enter debug mode - no response for {missing_str}!")

    def on_debug_mode_coord_received(self, x, y):
        """Handle coordinate response when entering debug mode"""
        if self.waiting_for_debug_mode_coord:
            # Clear coordinate flag
            self.waiting_for_debug_mode_coord = False

            # Update coordinate display
            self.x_coord_var.set(str(x))
            self.y_coord_var.set(str(y))
            self.add_message(f"Received coordinates: X={x}, Y={y}")

            # Check if we also received brightness
            self.check_debug_mode_ready()
        else:
            # Normal coordinate update
            self.update_coord_display(x, y)

    def on_debug_mode_brightness_received(self, brightness):
        """Handle brightness response when entering debug mode"""
        if self.waiting_for_debug_mode_brightness:
            # Clear brightness flag
            self.waiting_for_debug_mode_brightness = False

            # Update brightness display
            self.brightness_var.set(brightness)
            self.brightness_label.config(text=f"{brightness}%")
            self.add_message(f"Received brightness: {brightness}%")

            # Check if we also received coordinates
            self.check_debug_mode_ready()
        else:
            # Normal brightness update (if needed in the future)
            self.brightness_var.set(brightness)
            self.brightness_label.config(text=f"{brightness}%")
            self.add_message(f"Brightness updated: {brightness}%")

    def check_debug_mode_ready(self):
        """Check if both coordinate and brightness responses received, then complete debug mode entry"""
        # Only proceed if both flags are cleared (both responses received)
        if not self.waiting_for_debug_mode_coord and not self.waiting_for_debug_mode_brightness:
            # Cancel timeout timer
            if self.debug_mode_timeout_timer:
                self.root.after_cancel(self.debug_mode_timeout_timer)
                self.debug_mode_timeout_timer = None

            # Re-enable and update debug button
            self.debug_btn.config(state=tk.NORMAL, text="Stop Debug")

            # Show success message
            self.add_message("Debug mode started successfully!")
            self.add_message("Device will send images")

    def add_message(self, message):
        """Add message to display"""
        timestamp = datetime.now().strftime('%H:%M:%S.%f')[:-3]
        full_message = f"[{timestamp}] {message}\n"

        self.message_text.config(state=tk.NORMAL)
        self.message_text.insert(tk.END, full_message)
        self.message_text.see(tk.END)
        self.message_text.config(state=tk.DISABLED)

    def update_message_display(self):
        """Update message display from queue"""
        try:
            while True:
                message = self.message_queue.get_nowait()
                self.add_message(message)

                # Update image counter
                if self.receiver:
                    self.info_label.config(text=f"Images received: {self.receiver.image_counter}")
        except queue.Empty:
            pass

        self.root.after(100, self.update_message_display)

    def update_image_display(self):
        """Update image display from queue"""
        try:
            while True:
                msg_type, image, filename = self.image_queue.get_nowait()
                if msg_type == 'image':
                    self.display_image(image, filename)
        except queue.Empty:
            pass

        self.root.after(100, self.update_image_display)

    def update_coord_display_from_queue(self):
        """Update coordinate display from queue"""
        try:
            while True:
                x, y = self.coord_queue.get_nowait()
                # Use special handler if waiting for debug mode entry
                self.on_debug_mode_coord_received(x, y)
        except queue.Empty:
            pass

        self.root.after(100, self.update_coord_display_from_queue)

    def update_save_result_from_queue(self):
        """Update save result display from queue"""
        try:
            while True:
                result = self.save_result_queue.get_nowait()

                # Cancel timeout timer if still running
                if self.save_timeout_timer:
                    self.root.after_cancel(self.save_timeout_timer)
                    self.save_timeout_timer = None

                # Re-enable save button
                if self.receiver and self.receiver.serial and self.receiver.serial.is_open:
                    self.btn_save_params.config(state=tk.NORMAL, text="Save Parameters")

                # Show result message
                if result == IMG_USB_SAVE_SUCCESS:
                    messagebox.showinfo("Save Success", "Parameters saved successfully!")
                    self.add_message("Parameters saved successfully!")
                elif result == IMG_USB_SAVE_FAIL:
                    messagebox.showerror("Save Failed", "Failed to save parameters.\nPlease try again.")
                    self.add_message("Failed to save parameters!")
                else:
                    messagebox.showwarning("Save Error", f"Unknown save result: 0x{result:02X}")
                    self.add_message(f"Unknown save result: 0x{result:02X}")

        except queue.Empty:
            pass

        self.root.after(100, self.update_save_result_from_queue)

    def update_brightness_display_from_queue(self):
        """Update brightness display from queue"""
        try:
            while True:
                brightness = self.brightness_queue.get_nowait()
                self.on_debug_mode_brightness_received(brightness)
        except queue.Empty:
            pass

        self.root.after(100, self.update_brightness_display_from_queue)

    def update_disconnect_status_from_queue(self):
        """Update disconnect status from queue"""
        try:
            while True:
                error_msg = self.disconnect_queue.get_nowait()
                # Handle disconnect notification from receiver thread
                self.handle_receiver_disconnect(error_msg)
        except queue.Empty:
            pass

        self.root.after(100, self.update_disconnect_status_from_queue)

    def handle_receiver_disconnect(self, error_msg):
        """Handle disconnect notification from receiver thread"""
        # Only update GUI if receiver still exists and is connected
        if self.receiver:
            self.add_message(f"Connection lost: {error_msg}")
            self.add_message("Disconnected")
            self.status_label.config(text="Status: Disconnected", foreground="red")

            # Update connection button
            self.connect_btn.config(text="Connect")

            # Re-enable port selection
            self.port_combo.config(state="readonly")

            # Disable controls
            self.debug_btn.config(state=tk.DISABLED, text="Start Debug")
            self.brightness_scale.config(state=tk.DISABLED)
            self.btn_up.config(state=tk.DISABLED)
            self.btn_down.config(state=tk.DISABLED)
            self.btn_left.config(state=tk.DISABLED)
            self.btn_right.config(state=tk.DISABLED)
            self.btn_get_coord.config(state=tk.DISABLED)
            self.btn_set_coord.config(state=tk.DISABLED)
            self.btn_save_params.config(state=tk.DISABLED)
            self.x_coord_entry.config(state=tk.DISABLED)
            self.y_coord_entry.config(state=tk.DISABLED)

            # Clear receiver reference
            self.receiver = None

            # Show error message box
            messagebox.showerror("Connection Lost", f"Connection lost due to error:\n{error_msg}")

    def display_image(self, pil_image, filename):
        """Display image on canvas with auto-scaling"""
        try:
            # Get canvas dimensions
            canvas_width = self.image_canvas.winfo_width()
            canvas_height = self.image_canvas.winfo_height()

            # Use default size if canvas not yet sized
            if canvas_width <= 1:
                canvas_width = 500
            if canvas_height <= 1:
                canvas_height = 600

            # Get image dimensions
            img_width, img_height = pil_image.size

            # Calculate scaling factor to fit image in canvas
            scale_w = canvas_width / img_width
            scale_h = canvas_height / img_height
            scale = min(scale_w, scale_h, 1.0)  # Don't upscale

            # Calculate new dimensions
            new_width = int(img_width * scale)
            new_height = int(img_height * scale)

            # Resize image if needed
            if scale < 1.0:
                display_image = pil_image.resize((new_width, new_height), Image.LANCZOS)
            else:
                display_image = pil_image

            # Convert to PhotoImage
            self.current_photo = ImageTk.PhotoImage(display_image)

            # Clear canvas and display image
            self.image_canvas.delete("all")

            # Center the image
            x = (canvas_width - new_width) // 2
            y = (canvas_height - new_height) // 2

            self.image_canvas.create_image(x, y, anchor=tk.NW, image=self.current_photo)

            # Update info label
            self.image_info_label.config(
                text=f"{filename} - Original: {img_width}x{img_height}, Display: {new_width}x{new_height}"
            )

        except Exception as e:
            self.add_message(f"Error displaying image: {e}")


def main():
    """Main function"""
    root = tk.Tk()
    app = ImageReceiverGUI(root)
    root.mainloop()


if __name__ == '__main__':
    main()
