#!/usr/bin/env python3
"""Exercise the linked post-commit MCU callbacks with frozen SysTick and no NOR."""
import argparse
from pathlib import Path
import struct
import subprocess

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_CPU_ARM_CORTEX_M4, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--nm", default="arm-none-eabi-nm")
    args = parser.parse_args()
    symbols = {}
    for line in subprocess.check_output([args.nm, str(args.elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)

    for tx_full in (False, True):
        for panel_ready in (False, True):
            cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
            cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
            for base, size in ((0, 0x80000), (0x20000000, 0x10000), (0x40000000, 0x100000),
                               (0xe000e000, 0x2000)):
                cpu.mem_map(base, size)
            cpu.mem_write(0x14000, args.elf.with_suffix(".bin").read_bytes())
            cpu.mem_write(symbols["ota_boot_committed"], b"\x01")
            cpu.mem_write(symbols["panel_ready"], bytes([panel_ready]))
            cpu.mem_write(symbols["CyclesPerUs"], struct.pack("<I", 20))
            cpu.mem_write(0x40042004, struct.pack("<I", 2 if tx_full else 1))
            payload = b"final reply\r\n"
            cpu.mem_write(0x20000100, payload)
            reset_writes = []
            tx = bytearray()

            def write(uc, access, addr, size, value, data):
                if addr == 0x40042000:
                    tx.append(value & 255)
                elif addr == 0xe000ed0c and value & 0xffff0004 == 0x05fa0004:
                    reset_writes.append(value)
                    uc.emu_stop()
                elif 0x4004a800 <= addr < 0x4004ac00:
                    raise AssertionError("unexpected SFC transaction after commit")

            def read(uc, access, addr, size, value, data):
                if 0x4004a800 <= addr < 0x4004ac00:
                    raise AssertionError("unexpected SFC read after commit")

            cpu.hook_add(UC_HOOK_MEM_READ, read)
            cpu.hook_add(UC_HOOK_MEM_WRITE, write)
            cpu.reg_write(UC_ARM_REG_SP, 0x20010000)
            cpu.reg_write(UC_ARM_REG_LR, 0x1001)
            cpu.reg_write(UC_ARM_REG_R1, 0x20000100)
            cpu.reg_write(UC_ARM_REG_R2, len(payload))
            cpu.emu_start(symbols["board_ota_reply"] | 1, 0x1000, count=30000000)
            assert cpu.reg_read(UC_ARM_REG_PC) == 0x1000
            assert bool(cpu.reg_read(UC_ARM_REG_R0)) == (not tx_full)
            assert tx == (b"" if tx_full else payload)
            cpu.emu_start(symbols["guard_restart"] | 1, 0x1000, count=30000000)
            assert len(reset_writes) == 1, (tx_full, panel_ready)
            print(f"TX full={tx_full}, panel ready={panel_ready}: SYSRESETREQ")


if __name__ == "__main__":
    main()
