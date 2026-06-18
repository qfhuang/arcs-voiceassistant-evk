#!/usr/bin/env python3
# -*- coding: utf-8 -*-

# python.exe .\serial_capture.py -p COM10  -b 921600 -o output_05302211_fan_on.pcm --fan-on 1 --wakeup-marker on

"""
USB CDC串口录音脚本 - 使用自定义协议
详细协议规范请参考：docs/usb_cdc_protocol.md
"""

import argparse
import ctypes
import hashlib
import os
import queue
import serial
import struct
import sys
import threading
import time
from datetime import datetime
from enum import IntEnum


class FrameType(IntEnum):
    """帧类型定义"""
    CMD_REQUEST = 0x01
    CMD_RESPONSE = 0x02
    AUDIO_DATA = 0x03
    MD5_DATA = 0x04


class CommandID(IntEnum):
    """命令码定义"""
    START_RECORD = 0x01
    STOP_RECORD = 0x02
    QUERY_STATUS = 0x03
    START_AUDIO_TRANSFER = 0x04
    SET_WAKEUP_MARKER = 0x05


class StatusCode(IntEnum):
    """状态码定义"""
    OK = 0x00
    ERROR = 0x01
    BUSY = 0x02
    UNSUPPORTED = 0x03


class ParseState(IntEnum):
    """解析状态机"""
    MAGIC1 = 0
    MAGIC2 = 1
    TYPE = 2
    LENGTH = 3
    DATA = 4
    CHECKSUM = 5


class CDCProtocol:
    """CDC协议处理类"""

    MAGIC_MSB = 0xAA
    MAGIC_LSB = 0x55
    MAGIC = bytes((MAGIC_MSB, MAGIC_LSB))
    HEADER_SIZE = 7

    # 数据长度限制 - 区分命令帧和音频帧
    MAX_CMD_DATA_SIZE = 64
    MAX_AUDIO_DATA_SIZE = 1024 * 1024

    def __init__(self):
        self.stream_buffer = bytearray()
        self.reset()

    def reset(self):
        """重置解析器状态"""
        self.state = ParseState.MAGIC1
        self.frame_type = 0
        self.data_length = 0
        self.data = bytearray()
        self.length_buf = bytearray()
        self.checksum = 0

    @staticmethod
    def calc_checksum(data):
        """计算XOR校验和"""
        checksum = 0
        for byte in data:
            checksum ^= byte
        return checksum

    @classmethod
    def max_data_size_for_type(cls, frame_type):
        """返回不同帧类型允许的最大长度"""
        if frame_type == FrameType.AUDIO_DATA:
            return cls.MAX_AUDIO_DATA_SIZE
        return cls.MAX_CMD_DATA_SIZE

    @classmethod
    def is_valid_data_length(cls, frame_type, data_length):
        """检查长度是否合法，避免失步后无限等待或内存膨胀"""
        return 0 <= data_length <= cls.max_data_size_for_type(frame_type)

    def build_frame(self, frame_type, data=b''):
        """构建协议帧"""
        frame = bytearray()
        frame.append(self.MAGIC_MSB)
        frame.append(self.MAGIC_LSB)
        frame.append(frame_type)
        frame.extend(struct.pack('<I', len(data)))
        frame.extend(data)
        frame.append(self.calc_checksum(frame))
        return bytes(frame)

    def build_cmd_request(self, cmd_id, params=b''):
        """构建命令请求帧"""
        data = bytearray()
        data.append(cmd_id)
        data.extend(params)
        return self.build_frame(FrameType.CMD_REQUEST, bytes(data))

    def parse_byte(self, byte):
        """
        解析单个字节
        返回：None=需要更多数据，dict=帧解析完成
        """
        if self.state == ParseState.MAGIC1:
            if byte == self.MAGIC_MSB:
                self.state = ParseState.MAGIC2

        elif self.state == ParseState.MAGIC2:
            if byte == self.MAGIC_LSB:
                self.state = ParseState.TYPE
            else:
                self.reset()
                if byte == self.MAGIC_MSB:
                    self.state = ParseState.MAGIC2

        elif self.state == ParseState.TYPE:
            self.frame_type = byte
            self.state = ParseState.LENGTH
            self.length_buf = bytearray()

        elif self.state == ParseState.LENGTH:
            self.length_buf.append(byte)
            if len(self.length_buf) >= 4:
                self.data_length = struct.unpack('<I', self.length_buf)[0]
                if not self.is_valid_data_length(self.frame_type, self.data_length):
                    self.reset()
                    return None

                self.data = bytearray()
                if self.data_length > 0:
                    self.state = ParseState.DATA
                else:
                    self.state = ParseState.CHECKSUM

        elif self.state == ParseState.DATA:
            self.data.append(byte)
            if len(self.data) >= self.data_length:
                self.state = ParseState.CHECKSUM

        elif self.state == ParseState.CHECKSUM:
            self.checksum = byte

            if self.frame_type != FrameType.AUDIO_DATA:
                frame_for_check = bytearray()
                frame_for_check.append(self.MAGIC_MSB)
                frame_for_check.append(self.MAGIC_LSB)
                frame_for_check.append(self.frame_type)
                frame_for_check.extend(struct.pack('<I', self.data_length))
                frame_for_check.extend(self.data)

                calc_checksum = self.calc_checksum(frame_for_check)
                if calc_checksum != self.checksum:
                    print(
                        f"[警告] 校验和错误: 期望0x{calc_checksum:02X}, 收到0x{self.checksum:02X}"
                    )
                    self.reset()
                    return None

            frame = {
                'type': self.frame_type,
                'data': bytes(self.data),
            }
            self.reset()
            return frame

        return None

    def feed_data(self, chunk):
        """批量喂入串口数据，按帧返回解析结果。"""
        if not chunk:
            return []

        frames = []
        self.stream_buffer.extend(chunk)

        while True:
            start = self.stream_buffer.find(self.MAGIC)
            if start < 0:
                if self.stream_buffer and self.stream_buffer[-1] == self.MAGIC_MSB:
                    self.stream_buffer[:] = self.stream_buffer[-1:]
                else:
                    self.stream_buffer.clear()
                break

            if start > 0:
                del self.stream_buffer[:start]

            if len(self.stream_buffer) < self.HEADER_SIZE:
                break

            frame_type = self.stream_buffer[2]
            data_length = struct.unpack_from('<I', self.stream_buffer, 3)[0]
            if not self.is_valid_data_length(frame_type, data_length):
                del self.stream_buffer[0]
                continue

            total_frame_size = self.HEADER_SIZE + data_length + 1
            if len(self.stream_buffer) < total_frame_size:
                break

            payload_end = self.HEADER_SIZE + data_length
            checksum = self.stream_buffer[payload_end]

            if frame_type != FrameType.AUDIO_DATA:
                calc_checksum = self.calc_checksum(self.stream_buffer[:payload_end])
                if calc_checksum != checksum:
                    print(
                        f"[警告] 校验和错误: 期望0x{calc_checksum:02X}, 收到0x{checksum:02X}"
                    )
                    del self.stream_buffer[0]
                    continue

            frames.append({
                'type': frame_type,
                'data': bytes(self.stream_buffer[self.HEADER_SIZE:payload_end]),
            })
            del self.stream_buffer[:total_frame_size]

        return frames


class BufferedPCMWriter:
    """批量刷盘，避免接收线程被频繁 flush 拖慢。"""

    def __init__(self, file_obj, flush_interval=0.25, flush_threshold=256 * 1024, clock=None):
        self.file_obj = file_obj
        self.flush_interval = flush_interval
        self.flush_threshold = flush_threshold
        self.clock = clock or time.monotonic
        self.pending_bytes = 0
        self.last_flush_time = self.clock()

    def write(self, data):
        self.file_obj.write(data)
        self.pending_bytes += len(data)

        now = self.clock()
        if self.pending_bytes >= self.flush_threshold:
            self.flush(now=now)
        elif self.pending_bytes > 0 and (now - self.last_flush_time) >= self.flush_interval:
            self.flush(now=now)

    def flush(self, now=None, force=False):
        if not force and self.pending_bytes == 0:
            return

        self.file_obj.flush()
        self.pending_bytes = 0
        self.last_flush_time = self.clock() if now is None else now

    def close(self):
        self.flush(force=True)


class AudioRecorder:
    """音频录音器"""

    FILE_BUFFER_SIZE = 1024 * 1024
    PCM_FLUSH_INTERVAL = 0.25
    PCM_FLUSH_THRESHOLD = 256 * 1024
    PROGRESS_INTERVAL = 0.5
    MAX_READ_CHUNK_SIZE = 64 * 1024
    SERIAL_RX_BUFFER_SIZE = 1024 * 1024
    SERIAL_TX_BUFFER_SIZE = 64 * 1024
    DEFAULT_SAMPLE_RATE = 16000
    DEFAULT_CHANNELS = 6
    DEFAULT_BIT_DEPTH = 16
    DEFAULT_WINDOWS_READ_TIMEOUT_MS = 5.0
    MD5_WAIT_TIMEOUT = 10.0

    def __init__(self, port, baudrate, output_file, timeout=1, sensitivity=1,
                 fan_on=0, wakeup_marker=None, windows_read_timeout_ms=None,
                 sample_rate=DEFAULT_SAMPLE_RATE, channels=DEFAULT_CHANNELS,
                 bit_depth=DEFAULT_BIT_DEPTH):
        self.port = port
        self.baudrate = baudrate
        self.output_file = output_file
        self.timeout = timeout
        self.sensitivity = sensitivity
        self.fan_on = fan_on
        self.wakeup_marker = wakeup_marker
        self.sample_rate = sample_rate
        self.channels = channels
        self.bit_depth = bit_depth
        self.bytes_per_sample = max(self.bit_depth // 8, 1)
        if windows_read_timeout_ms is None:
            windows_read_timeout_ms = self.DEFAULT_WINDOWS_READ_TIMEOUT_MS
        self.windows_read_timeout = max(float(windows_read_timeout_ms), 0.001) / 1000.0

        self.serial = None
        self.protocol = CDCProtocol()
        self.audio_file = None
        self.audio_writer = None
        self.md5_ctx = hashlib.md5()

        self.byte_count = 0
        self.frame_count = 0
        self.expected_seq_num = 0
        self.sequence_jump_count = 0
        self.missing_frame_count = 0
        self.device_md5 = None
        self.running = False
        self.recording = False
        self.audio_transfer_started = False
        self.audio_before_start_warned = False
        self.pcm_alignment_warned = False
        self.audio_compat_start_used = False
        self.thread_error = None
        self.md5_received = threading.Event()

        self.rx_thread = None
        self.processor_thread = None
        self.raw_data_queue = None
        self.last_progress_time = 0.0

    def _serial_read_timeout(self):
        """Windows 上保持短读超时，尽快清空 CDC 接收缓冲。"""
        if os.name != 'nt':
            return self.timeout

        if self.timeout is None or self.timeout <= 0:
            return self.windows_read_timeout
        return min(self.timeout, self.windows_read_timeout)

    def _md5_wait_timeout(self):
        return self.MD5_WAIT_TIMEOUT

    def _query_effective_serial_buffer_sizes(self):
        """Windows 上尽量查询驱动当前实际采用的 RX/TX 缓冲大小。"""
        if os.name != 'nt':
            return None

        port_handle = getattr(self.serial, '_port_handle', None)
        if not port_handle:
            return None

        class COMMPROP(ctypes.Structure):
            _fields_ = [
                ('wPacketLength', ctypes.c_ushort),
                ('wPacketVersion', ctypes.c_ushort),
                ('dwServiceMask', ctypes.c_uint32),
                ('dwReserved1', ctypes.c_uint32),
                ('dwMaxTxQueue', ctypes.c_uint32),
                ('dwMaxRxQueue', ctypes.c_uint32),
                ('dwMaxBaud', ctypes.c_uint32),
                ('dwProvSubType', ctypes.c_uint32),
                ('dwProvCapabilities', ctypes.c_uint32),
                ('dwSettableParams', ctypes.c_uint32),
                ('dwSettableBaud', ctypes.c_uint32),
                ('wSettableData', ctypes.c_ushort),
                ('wSettableStopParity', ctypes.c_ushort),
                ('dwCurrentTxQueue', ctypes.c_uint32),
                ('dwCurrentRxQueue', ctypes.c_uint32),
                ('dwProvSpec1', ctypes.c_uint32),
                ('dwProvSpec2', ctypes.c_uint32),
                ('wcProvChar', ctypes.c_wchar * 1),
            ]

        try:
            props = COMMPROP()
            get_comm_properties = ctypes.WinDLL('kernel32', use_last_error=True).GetCommProperties
            get_comm_properties.argtypes = [ctypes.c_void_p, ctypes.POINTER(COMMPROP)]
            get_comm_properties.restype = ctypes.c_int
            if not get_comm_properties(port_handle, ctypes.byref(props)):
                return None

            rx_size = props.dwCurrentRxQueue or props.dwMaxRxQueue or None
            tx_size = props.dwCurrentTxQueue or props.dwMaxTxQueue or None
            if rx_size is None and tx_size is None:
                return None
            return rx_size, tx_size
        except (AttributeError, OSError, ValueError):
            return None

    def _print_final_serial_buffer_sizes(self, rx_size, tx_size):
        print(f"串口驱动缓冲区最终值: RX={rx_size} TX={tx_size}")

    def _configure_serial_buffers(self):
        """尽量增大驱动接收缓冲区，Windows 上收益更明显。"""
        rx_size = self.SERIAL_RX_BUFFER_SIZE
        tx_size = self.SERIAL_TX_BUFFER_SIZE

        if not hasattr(self.serial, 'set_buffer_size'):
            self._print_final_serial_buffer_sizes(rx_size, tx_size)
            return

        try:
            self.serial.set_buffer_size(
                rx_size=rx_size,
                tx_size=tx_size,
            )
        except (AttributeError, NotImplementedError, OSError, ValueError, serial.SerialException):
            self._print_final_serial_buffer_sizes(rx_size, tx_size)
            return

        effective_sizes = self._query_effective_serial_buffer_sizes()
        if effective_sizes is not None:
            rx_size, tx_size = effective_sizes
        self._print_final_serial_buffer_sizes(rx_size, tx_size)

    def connect(self):
        """连接串口"""
        try:
            self.serial = serial.Serial(
                port=self.port,
                baudrate=self.baudrate,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=self._serial_read_timeout(),
            )

            print(f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] 串口已打开: {self.port}")
            print(f"波特率: {self.baudrate}")
            print(f"输出文件: {self.output_file}")
            print(f"音频格式: {self.sample_rate} Hz / {self.bit_depth}-bit / {self.channels}ch interleaved PCM")
            print(f"唤醒灵敏度: {self.sensitivity}")
            print(f"算法开关风模式: {'开风' if self.fan_on else '关风'}")
            if self.wakeup_marker is not None:
                print(f"唤醒标记音频帧: {'开启' if self.wakeup_marker else '关闭'}")
            print("-" * 50)

            self._configure_serial_buffers()

            self.serial.reset_input_buffer()
            self.serial.reset_output_buffer()
            print("串口缓存已清空")

            return True

        except serial.SerialException as e:
            print(f"串口错误: {e}", file=sys.stderr)
            return False

    def disconnect(self):
        """断开串口"""
        if self.serial and self.serial.is_open:
            self.serial.close()
            print(f"[{datetime.now().strftime('%Y-%m-%d %H:%M:%S')}] 串口已关闭")

    def send_command(self, cmd_id, params=b''):
        """发送命令"""
        if not self.serial or not self.serial.is_open:
            return False

        try:
            frame = self.protocol.build_cmd_request(cmd_id, params)
            self.serial.write(frame)
            self.serial.flush()

            cmd_name = {
                CommandID.START_RECORD: "开始录音",
                CommandID.STOP_RECORD: "停止录音",
                CommandID.QUERY_STATUS: "查询状态",
                CommandID.START_AUDIO_TRANSFER: "开始传输音频",
                CommandID.SET_WAKEUP_MARKER: "设置唤醒标记音频帧",
            }.get(cmd_id, f"未知命令(0x{cmd_id:02X})")

            print(f"[命令] 发送: {cmd_name}")
            return True

        except Exception as e:
            print(f"[错误] 发送命令失败: {e}")
            return False

    def _print_progress(self, seq_num, force=False):
        """限频打印，避免控制台输出成为性能瓶颈。"""
        now = time.monotonic()
        if not force and (now - self.last_progress_time) < self.PROGRESS_INTERVAL:
            return

        message = (
            f"\r已接收: {self.byte_count} 字节 "
            f"(帧数: {self.frame_count}, 序列号: {seq_num})"
        )
        if self.sequence_jump_count:
            message += (
                f" [跳变: {self.sequence_jump_count}, "
                f"推测丢失: {self.missing_frame_count}]"
            )

        sys.stdout.write(message)
        sys.stdout.flush()
        self.last_progress_time = now

    def handle_cmd_response(self, data):
        """处理命令响应"""
        if len(data) < 2:
            print("\n[警告] 命令响应数据过短")
            return

        cmd_id = data[0]
        status = data[1]
        response_data = data[2:] if len(data) > 2 else b''

        cmd_name = {
            CommandID.START_RECORD: "开始录音",
            CommandID.STOP_RECORD: "停止录音",
            CommandID.QUERY_STATUS: "查询状态",
            CommandID.START_AUDIO_TRANSFER: "开始传输音频",
            CommandID.SET_WAKEUP_MARKER: "设置唤醒标记音频帧",
        }.get(cmd_id, f"0x{cmd_id:02X}")

        status_name = {
            StatusCode.OK: "成功",
            StatusCode.ERROR: "失败",
            StatusCode.BUSY: "忙碌",
            StatusCode.UNSUPPORTED: "不支持",
        }.get(status, f"0x{status:02X}")

        print(f"\n[响应] {cmd_name}: {status_name}")

        if cmd_id == CommandID.QUERY_STATUS and status == StatusCode.OK and len(response_data) >= 9:
            state = response_data[0]
            total_bytes = struct.unpack('<I', response_data[1:5])[0]
            seq_num = struct.unpack('<I', response_data[5:9])[0]
            state_name = "正在录音" if state == 0x01 else "空闲"
            print(f"  状态: {state_name}")
            print(f"  已传输: {total_bytes} 字节")
            print(f"  序列号: {seq_num}")

    def handle_cmd_request(self, data):
        """处理设备侧无需响应的命令通知"""
        if len(data) < 1:
            print("\n[警告] 命令通知数据过短")
            return

        cmd_id = data[0]
        if cmd_id == CommandID.START_AUDIO_TRANSFER:
            self.audio_transfer_started = True
            self.audio_before_start_warned = False
            self.audio_compat_start_used = False
            self.expected_seq_num = 0
            print("\n[通知] 设备开始传输音频，开始落盘")
        else:
            print(f"\n[警告] 未知命令通知: 0x{cmd_id:02X}")

    def handle_audio_data(self, data):
        """处理音频数据"""
        if len(data) < 4:
            print("\n[警告] 音频数据过短")
            return

        seq_num = struct.unpack('<I', data[0:4])[0]
        pcm_data = data[4:]

        if not self.audio_transfer_started:
            if seq_num == 0:
                self.audio_transfer_started = True
                self.audio_before_start_warned = False
                self.audio_compat_start_used = True
                self.expected_seq_num = 0
                print("\n[兼容] 未收到音频开始通知，检测到 seq=0 音频帧，按旧固件协议开始落盘")
            else:
                if not self.audio_before_start_warned:
                    print("\n[警告] 收到音频开始通知前的音频帧，已丢弃")
                    self.audio_before_start_warned = True
                return

        sample_frame_bytes = self.channels * self.bytes_per_sample
        if sample_frame_bytes > 0 and len(pcm_data) % sample_frame_bytes != 0:
            if not self.pcm_alignment_warned:
                print(
                    f"\n[警告] 音频帧PCM长度{len(pcm_data)}未按"
                    f"{self.channels}路/{self.bit_depth}bit对齐"
                )
                self.pcm_alignment_warned = True

        if seq_num != self.expected_seq_num:
            self.sequence_jump_count += 1
            if seq_num > self.expected_seq_num:
                self.missing_frame_count += seq_num - self.expected_seq_num
            print(f"\n[警告] 序列号跳变: 期望{self.expected_seq_num}, 收到{seq_num}")

        self.expected_seq_num = seq_num + 1

        if self.audio_writer:
            self.audio_writer.write(pcm_data)

        self.md5_ctx.update(pcm_data)
        self.byte_count += len(pcm_data)
        self.frame_count += 1
        self._print_progress(seq_num)

    def handle_md5_data(self, data):
        """处理MD5数据"""
        if len(data) != 16:
            print(f"\n[警告] MD5数据长度错误: {len(data)}")
            return

        if self.audio_writer:
            self.audio_writer.flush(force=True)

        self.device_md5 = data.hex()
        self.md5_received.set()
        print(f"\n[MD5] 设备端: {self.device_md5}")

    def handle_frame(self, frame):
        """处理接收到的帧"""
        frame_type = frame['type']
        data = frame['data']

        if frame_type == FrameType.CMD_REQUEST:
            self.handle_cmd_request(data)
        elif frame_type == FrameType.CMD_RESPONSE:
            self.handle_cmd_response(data)
        elif frame_type == FrameType.AUDIO_DATA:
            self.handle_audio_data(data)
        elif frame_type == FrameType.MD5_DATA:
            self.handle_md5_data(data)
        else:
            print(f"\n[警告] 未知帧类型: 0x{frame_type:02X}")

    def processor_thread_func(self):
        """处理线程：串口读线程只搬运字节，这里负责解析和落盘。"""
        parser = CDCProtocol()

        while True:
            chunk = self.raw_data_queue.get()
            stop_after_chunk = chunk is None

            try:
                if chunk is not None:
                    for frame in parser.feed_data(chunk):
                        self.handle_frame(frame)
            except Exception as e:
                self.thread_error = e
                self.running = False
                self.recording = False
                print(f"\n[错误] 处理线程异常: {e}")
            finally:
                self.raw_data_queue.task_done()

            if stop_after_chunk:
                break

    def receive_thread_func(self):
        """接收线程函数：只负责尽快把字节从串口搬到内存队列。"""

        while self.running:
            try:
                if not self.serial or not self.serial.is_open:
                    break

                data = self.serial.read(self.MAX_READ_CHUNK_SIZE)
                if not data:
                    continue

                self.raw_data_queue.put(data)

            except Exception as e:
                self.thread_error = e
                self.running = False
                self.recording = False
                print(f"\n[错误] 接收线程异常: {e}")
                break

    def start_recording(self):
        """开始录音"""
        try:
            self.audio_file = open(
                self.output_file,
                'wb',
                buffering=self.FILE_BUFFER_SIZE,
            )
        except IOError as e:
            print(f"文件错误: {e}", file=sys.stderr)
            return False

        self.audio_writer = BufferedPCMWriter(
            self.audio_file,
            flush_interval=self.PCM_FLUSH_INTERVAL,
            flush_threshold=self.PCM_FLUSH_THRESHOLD,
        )

        self.byte_count = 0
        self.frame_count = 0
        self.expected_seq_num = 0
        self.sequence_jump_count = 0
        self.missing_frame_count = 0
        self.md5_ctx = hashlib.md5()
        self.device_md5 = None
        self.thread_error = None
        self.audio_transfer_started = False
        self.audio_before_start_warned = False
        self.pcm_alignment_warned = False
        self.audio_compat_start_used = False
        self.last_progress_time = 0.0
        self.md5_received.clear()

        self.raw_data_queue = queue.Queue()
        self.running = True
        self.processor_thread = threading.Thread(
            target=self.processor_thread_func,
            daemon=True,
        )
        self.processor_thread.start()

        self.rx_thread = threading.Thread(target=self.receive_thread_func, daemon=True)
        self.rx_thread.start()

        print("-" * 50)
        if not self.send_command(CommandID.START_RECORD, bytes([self.sensitivity, self.fan_on])):
            self.running = False
            self.raw_data_queue.put(None)
            if self.processor_thread:
                self.processor_thread.join(timeout=1)
            if self.rx_thread:
                self.rx_thread.join(timeout=1)
            if self.audio_writer:
                self.audio_writer.close()
                self.audio_writer = None
            if self.audio_file:
                self.audio_file.close()
                self.audio_file = None
            return False

        time.sleep(0.5)
        if self.thread_error:
            return False

        self.recording = True
        print("开始接收音频数据... (按 Ctrl+C 停止)")
        print("-" * 50)
        return True

    def stop_recording(self):
        """停止录音"""
        if not self.recording and not self.running:
            return

        if self.recording:
            print("\n\n停止录音...")
            print("-" * 50)
            self.send_command(CommandID.STOP_RECORD)
            print("等待设备发送MD5...")
            wait_deadline = time.monotonic() + self._md5_wait_timeout()
            while time.monotonic() < wait_deadline and self.thread_error is None:
                if self.md5_received.wait(timeout=0.05):
                    break

            if not self.md5_received.is_set():
                print("[警告] 在等待窗口内未收到设备端MD5，准备结束接收")

        self.recording = False
        self.running = False

        if self.rx_thread:
            self.rx_thread.join(timeout=max(1.0, self.timeout + 1.0))

        if self.raw_data_queue:
            self.raw_data_queue.put(None)

        if self.processor_thread:
            self.processor_thread.join(timeout=3)

        if self.audio_writer:
            self.audio_writer.close()
            self.audio_writer = None

        if self.audio_file:
            self.audio_file.close()
            self.audio_file = None

        local_md5 = self.md5_ctx.hexdigest()
        self._print_progress(self.expected_seq_num - 1 if self.expected_seq_num else 0, force=True)
        print()
        print("-" * 50)
        print("录音完成!")
        print(f"总字节数: {self.byte_count}")
        print(f"总帧数: {self.frame_count}")
        if self.sequence_jump_count:
            print(f"序列号跳变次数: {self.sequence_jump_count}")
            print(f"推测丢失帧数: {self.missing_frame_count}")
        print(f"PC端MD5: {local_md5}")

        if self.device_md5:
            print(f"设备端MD5: {self.device_md5}")
            if local_md5 == self.device_md5:
                print("MD5校验: 通过 ✓")
            else:
                print("MD5校验: 失败 ✗")
                print("[警告] 数据可能在传输过程中损坏!")
        else:
            print("设备端MD5: 未收到")

        if self.thread_error:
            print(f"[警告] 后台线程异常: {self.thread_error}")

        print("-" * 50)

    def run(self):
        """运行录音"""
        if not self.connect():
            return False

        success = False
        try:
            if self.wakeup_marker is not None:
                marker_value = 1 if self.wakeup_marker else 0
                if not self.send_command(CommandID.SET_WAKEUP_MARKER, bytes([marker_value])):
                    return False
                time.sleep(0.1)

            if not self.start_recording():
                return False

            while self.recording and self.thread_error is None:
                time.sleep(0.1)

            success = self.thread_error is None

        except KeyboardInterrupt:
            print("\n\n用户中断")

        finally:
            self.stop_recording()
            self.disconnect()

        return success


def main():
    parser = argparse.ArgumentParser(
        description='USB CDC串口录音工具 - 使用自定义协议',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog='''
使用示例:
  # Linux
  %(prog)s -p /dev/ttyACM0 -b 115200 -o output.pcm

  # Windows
  %(prog)s -p COM3 -b 115200 -o output.pcm

  # 指定超时时间
  %(prog)s -p /dev/ttyACM0 -b 921600 -o data.pcm -t 2

  # 指定本次唤醒算法启动灵敏度：0=易唤醒, 1=默认, 2=难唤醒
  %(prog)s -p /dev/ttyACM0 -b 921600 -o data.pcm --sensitivity 0

  # 指定算法开关风模式：0=关风, 1=开风
  %(prog)s -p /dev/ttyACM0 -b 921600 -o data.pcm --fan-on 1

  # 开启唤醒标记音频帧；CP收到主唤醒后会插入一帧0xffff音频
  %(prog)s -p /dev/ttyACM0 -b 921600 -o data.pcm --wakeup-marker on

  # 当前算法输出为6路16-bit交错PCM，默认按6路校验长度
  %(prog)s -p /dev/ttyACM0 -b 921600 -o data.pcm --channels 6

协议说明:
  本工具使用自定义二进制协议进行通信，详见 docs/usb_cdc_protocol.md

  命令流程:
  1. PC发送"开始录音"命令
  2. 设备响应确认
  3. 设备持续发送音频数据帧（带序列号）
  4. PC发送"停止录音"命令
  5. 设备发送MD5校验值
  6. PC对比MD5验证数据完整性
        ''',
    )

    parser.add_argument(
        '-p', '--port',
        required=True,
        help='串口号 (Linux: /dev/ttyACM0, Windows: COM3)',
    )

    parser.add_argument(
        '-b', '--baudrate',
        type=int,
        required=True,
        help='波特率 (如: 9600, 115200, 921600)',
    )

    parser.add_argument(
        '-o', '--output',
        required=True,
        help='输出文件路径 (.pcm)',
    )

    parser.add_argument(
        '-t', '--timeout',
        type=float,
        default=1,
        help='串口读取超时时间(秒), 默认: 1',
    )

    parser.add_argument(
        '--sensitivity',
        type=int,
        choices=(0, 1, 2),
        default=1,
        help='本次启动唤醒算法的灵敏度: 0=易唤醒, 1=默认, 2=难唤醒; 默认: 1',
    )

    parser.add_argument(
        '--fan-on',
        type=int,
        choices=(0, 1),
        default=0,
        help='本次启动唤醒算法的开关风模式: 0=关风, 1=开风; 默认: 0',
    )

    parser.add_argument(
        '--wakeup-marker',
        choices=('on', 'off'),
        default=None,
        help='发送命令开启/关闭唤醒标记音频帧: on=开启, off=关闭; 默认不发送该命令',
    )

    parser.add_argument(
        '--win-read-timeout-ms',
        type=float,
        default=AudioRecorder.DEFAULT_WINDOWS_READ_TIMEOUT_MS,
        help='Windows 下串口短读超时(毫秒), 默认: 5',
    )

    parser.add_argument(
        '--sample-rate',
        type=int,
        default=AudioRecorder.DEFAULT_SAMPLE_RATE,
        help=f'PCM采样率，仅用于打印/校验提示; 默认: {AudioRecorder.DEFAULT_SAMPLE_RATE}',
    )

    parser.add_argument(
        '--channels',
        type=int,
        choices=range(1, 17),
        default=AudioRecorder.DEFAULT_CHANNELS,
        metavar='1-16',
        help=f'PCM通道数，仅用于打印/校验提示; 默认: {AudioRecorder.DEFAULT_CHANNELS}',
    )

    parser.add_argument(
        '--bit-depth',
        type=int,
        choices=(16,),
        default=AudioRecorder.DEFAULT_BIT_DEPTH,
        help=f'PCM位深，仅用于打印/校验提示; 默认: {AudioRecorder.DEFAULT_BIT_DEPTH}',
    )

    args = parser.parse_args()

    output_dir = os.path.dirname(args.output)
    if output_dir and not os.path.exists(output_dir):
        print(f"创建输出目录: {output_dir}")
        os.makedirs(output_dir, exist_ok=True)

    recorder = AudioRecorder(
        args.port,
        args.baudrate,
        args.output,
        args.timeout,
        sensitivity=args.sensitivity,
        fan_on=args.fan_on,
        wakeup_marker=None if args.wakeup_marker is None else args.wakeup_marker == 'on',
        windows_read_timeout_ms=args.win_read_timeout_ms,
        sample_rate=args.sample_rate,
        channels=args.channels,
        bit_depth=args.bit_depth,
    )
    success = recorder.run()

    sys.exit(0 if success else 1)


if __name__ == '__main__':
    main()
