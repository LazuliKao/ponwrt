#!/usr/bin/env python3
"""
把自编模块的 .gnu.linkonce.this_module 段替换成"与真机内核一致"的布局。

背景：insmod 会检查该段大小必须等于内核编译时的 sizeof(struct module)。
真机该值为 0x2c0（704B），自编为 0x440（1088B）。已确认两者字段前段一致
（state/list/name 与 init 指针偏移均为 0x138），差异集中在尾部。

做法：直接借用 PonWrt 原生模块中同段的字节骨架（全是 0 + 模块名字符串），
只把段大小改成 0x2c0、名字改成本模块名，并把 cleanup_module 的重定位
偏移改到真机布局里 exit 字段所在的位置（0x298）。

用法：python3 patch_modsize.py <自编.ko> <参考.ko> <输出.ko>
"""
import struct
import sys

SECT_NAME = ".gnu.linkonce.this_module"
RELA_NAME = ".rela.gnu.linkonce.this_module"
NAME_OFF = 0x18          # 两侧一致：name[MODULE_NAME_LEN] 的起始偏移
INIT_OFF = 0x138         # 两侧一致：init 函数指针
EXIT_OFF_TARGET = 0x298  # 真机布局里 exit 的偏移


class Elf:
    def __init__(self, path):
        self.path = path
        self.d = bytearray(open(path, "rb").read())
        assert self.d[:4] == b"\x7fELF", "不是 ELF 文件"
        assert self.d[4] == 2, "只支持 ELF64"
        (self.e_shoff,) = struct.unpack_from("<Q", self.d, 0x28)
        (self.e_shentsize,) = struct.unpack_from("<H", self.d, 0x3A)
        (self.e_shnum,) = struct.unpack_from("<H", self.d, 0x3C)
        (self.e_shstrndx,) = struct.unpack_from("<H", self.d, 0x3E)

    def shdr_off(self, i):
        return self.e_shoff + i * self.e_shentsize

    def shdr(self, i):
        # sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, ...
        return struct.unpack_from("<IIQQQQIIQQ", self.d, self.shdr_off(i))

    def set_sh_size(self, i, size):
        struct.pack_into("<Q", self.d, self.shdr_off(i) + 0x20, size)

    def sections(self):
        straddr = self.shdr(self.e_shstrndx)[4]
        out = []
        for i in range(self.e_shnum):
            name_off = self.shdr(i)[0]
            end = self.d.index(b"\0", straddr + name_off)
            out.append((self.d[straddr + name_off:end].decode(), i))
        return out

    def find(self, name):
        for nm, i in self.sections():
            if nm == name:
                return i
        raise KeyError(name)

    def save(self, path):
        open(path, "wb").write(self.d)


def main():
    ours_path, ref_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]

    ours = Elf(ours_path)
    ref = Elf(ref_path)

    # 1) 取参考模块里该段的字节骨架
    ri = ref.find(SECT_NAME)
    _, _, _, _, r_off, r_size = ref.shdr(ri)[:6]
    if r_size != 0x2C0:
        sys.exit(f"参考段大小异常: 0x{r_size:x}")
    skeleton = bytearray(ref.d[r_off:r_off + r_size])

    # 2) 段内只保留模块名字符串，其余清零（原骨架本来就基本全 0）
    name = b"slicdiag"
    skeleton[NAME_OFF:NAME_OFF + 64] = name.ljust(64, b"\0")

    # 3) 写回自编模块：内容换骨架，段长改 0x2c0
    oi = ours.find(SECT_NAME)
    o_off, o_size = ours.shdr(oi)[4], ours.shdr(oi)[5]
    if o_size < r_size:
        sys.exit("自编段比参考段还小，逻辑不成立")
    ours.d[o_off:o_off + r_size] = skeleton
    ours.d[o_off + r_size:o_off + o_size] = b"\0" * (o_size - r_size)  # 余量清零
    ours.set_sh_size(oi, r_size)

    # 4) 修正 cleanup_module 的重定位偏移（指向真机布局的 exit 位置）
    li = ours.find(RELA_NAME)
    l_off, l_size = ours.shdr(li)[4], ours.shdr(li)[5]
    n = l_size // 24
    fixed = 0
    for k in range(n):
        p = l_off + k * 24
        r_offset, r_info, r_addend = struct.unpack_from("<QQq", ours.d, p)
        if r_offset != INIT_OFF:                     # 非 init 的那条就是 exit
            struct.pack_into("<Q", ours.d, p, EXIT_OFF_TARGET)
            fixed += 1
    if fixed != 1:
        sys.exit(f"exit 重定位修正条数异常: {fixed}")

    # 5) 符号表里 __this_module 的大小也同步（部分工具会看）
    syms = {nm for nm, _ in ours.sections()}
    for cand in (".symtab",):
        if cand not in syms:
            continue
        si = ours.find(cand)
        s_off, s_size = ours.shdr(si)[4], ours.shdr(si)[5]
        strtab_off = ours.shdr(ours.shdr(si)[6])[4]
        for k in range(s_size // 24):
            p = s_off + k * 24
            st_name, st_info, st_other, st_shndx, st_value, st_size = \
                struct.unpack_from("<IBBHQQ", ours.d, p)
            end = ours.d.index(b"\0", strtab_off + st_name)
            if ours.d[strtab_off + st_name:end] == b"__this_module":
                struct.pack_into("<Q", ours.d, p + 16, r_size)

    ours.save(out_path)
    print(f"已写出 {out_path}: 段 0x{o_size:x} -> 0x{r_size:x}, "
          f"exit 重定位 -> 0x{EXIT_OFF_TARGET:x}")


if __name__ == "__main__":
    main()