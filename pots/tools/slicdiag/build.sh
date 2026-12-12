#!/bin/bash
# 一键：编译 slicdiag.ko -> 套用真机 struct module 布局 -> 输出 slicdiag-fixed.ko
set -e
cd /mnt/d/H3C/slicdiag
KBUILD_MODPOST_WARN=1 make >/dev/null
python3 patch_modsize.py slicdiag.ko \
  /home/dev/ponwrt-src/ponwrt-hm2004-du/files/lib/modules/6.18.60/an7581-zsi.ko \
  slicdiag-fixed.ko
readelf -SW slicdiag-fixed.ko | grep -m1 this_module